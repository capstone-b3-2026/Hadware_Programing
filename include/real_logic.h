#pragma once
#include "real_protocol.h"

namespace RealProtocol {
// One slot for EACH supported tracker ID, not an evicting 26-node table.
struct Cursor {
  uint32_t boot = 0, sequence = 0, event = 0, missing = 0;
  bool hasGps = false, hasEvent = false;
  uint8_t sos = 0;
  bool selectBoot(uint32_t candidate) {
    if (!candidate || (boot && candidate < boot)) return false;
    if (candidate != boot) { *this = Cursor{}; boot = candidate; }
    return true;
  }
  bool gps(uint32_t candidate, uint32_t &gap) {
    gap = 0;
    if (hasGps && !newer(candidate, sequence)) return false;
    if (hasGps) gap = candidate - sequence - 1;
    missing = UINT32_MAX - missing < gap ? UINT32_MAX : missing + gap;
    sequence = candidate; hasGps = true;
    return true;
  }
  bool transition(uint32_t candidate, uint8_t active) {
    if (!candidate || (hasEvent && !newer(candidate, event))) return false;
    event = candidate; sos = active; hasEvent = true; return true;
  }
};

struct SosState {
  uint32_t event = 0, attempt = 0, nextAt = 0, firstSentAt = 0;
  bool active = false, pending = false, confirmed = false;
  bool change(bool value, uint32_t now) {
    if (value == active || event == UINT32_MAX) return false;
    active = value; ++event; attempt = 0; nextAt = now;
    pending = true; confirmed = false; return true;
  }
  void sent(uint32_t now, uint32_t retryMs) {
    if (!attempt) firstSentAt = now;
    ++attempt; nextAt = now + retryMs;
  }
  bool acknowledge(const Packet &p, uint16_t node, uint32_t boot) {
    if (!pending || p.type != Type::SosAck || p.nodeId != node || p.bootId != boot ||
        p.eventId != event || p.sos != active || !p.attempt || p.attempt > attempt)
      return false;
    pending = false; confirmed = true; return true;
  }
};

class SosButton {
 public:
  // Return 1 = activate, -1 = local clear, 0 = no transition.
  int poll(bool pressed, bool active, uint32_t now, uint32_t debounce,
           uint32_t activateHold, uint32_t clearHold) {
    if (pressed != raw_) { raw_ = pressed; changedAt_ = now; }
    if (pressed != stable_ && now - changedAt_ >= debounce) {
      stable_ = pressed;
      if (stable_) {
        pressedAt_ = now; handled_ = false; clear_ = active;
#ifdef PORTABLE_TEST_LOG
        rawPressAt_ = changedAt_;
#endif
      }
    }
    if (stable_ && !handled_ && now - pressedAt_ >= (clear_ ? clearHold : activateHold)) {
      handled_ = true; return clear_ ? -1 : 1;
    }
    return 0;
  }
#ifdef PORTABLE_TEST_LOG
  bool pressed() const { return stable_; }
  uint32_t rawPressAt() const { return rawPressAt_; }
#endif
 private:
#ifdef PORTABLE_TEST_LOG
  uint32_t rawPressAt_ = 0;
#endif
  bool raw_ = false, stable_ = false, handled_ = false, clear_ = false;
  uint32_t changedAt_ = 0, pressedAt_ = 0;
};

struct BaseNode {
  Cursor cursor;
  Packet latest{};
  uint32_t receivedAt = 0;
  int16_t rssi = UNKNOWN_RSSI;
  bool cached = false;
};
struct BaseResult {
  bool emit = false, ack = false, bootChanged = false;
  bool oldBoot = false, lateGps = false;
  uint32_t gap = 0;
};
// Pure decision path shared by the real base and native regression tests.
inline BaseResult acceptAtBase(BaseNode &n, const Packet &p, int16_t rssi, uint32_t now) {
  BaseResult result;
  if (p.type != Type::Gps && p.type != Type::Sos) return result;
  uint32_t oldBoot = n.cursor.boot;
  if (!n.cursor.selectBoot(p.bootId)) { result.oldBoot = true; return result; }
  result.bootChanged = oldBoot != n.cursor.boot;
  if (result.bootChanged) n.cached = false;
  if (p.type == Type::Gps) {
    if (!n.cursor.gps(p.sequence, result.gap)) { result.lateGps = true; return result; }
    n.cursor.transition(p.eventId, p.sos);
  } else {
    result.ack = true;  // duplicate SOS must still be acknowledged
    if (!n.cursor.transition(p.eventId, p.sos)) return result;
    // A fresh SOS snapshot can recover a newer GPS sequence, but must not reset
    // the latest cursor. This also prevents later GPS rolling back its location.
    if (!n.cursor.hasGps || newer(p.sequence, n.cursor.sequence))
      n.cursor.gps(p.sequence, result.gap);
  }
  if (!n.cached || newer(p.sequence, n.latest.sequence) ||
      (p.sequence == n.latest.sequence && !newer(n.latest.trackerUptimeMs, p.trackerUptimeMs))) {
    n.latest = p; n.receivedAt = now; n.rssi = rssi; n.cached = true;
  }
  result.emit = true;
  return result;
}

// Latest GPS per node; independent event/retry state for SOS. Hearing another
// relay does NOT cancel a scheduled forwarding. SOS ACK uses bounded flooding
// over relays which saw this event, so it need not follow one fragile path.
struct RelayState {
  Cursor cursor;
  uint32_t sosAttempt = 0, ackAttempt = 0;
  uint32_t observedEvent = 0;
  bool receive(const Packet &p, uint16_t relayId) {
    if (p.type == Type::RelayStatus) return false;  // handled in a separate namespace/cache
    if (p.type == Type::SosAck && p.bootId != cursor.boot) return false;
    const uint32_t oldBoot = cursor.boot;
    if (!cursor.selectBoot(p.bootId)) return false;
    if (oldBoot != cursor.boot) { sosAttempt = ackAttempt = observedEvent = 0; }
    if (p.type == Type::SosAck) {
      if (observedEvent != p.eventId || p.attempt > sosAttempt ||
          (ackAttempt && !newer(p.attempt, ackAttempt)) || !p.ackTtl) return false;
      ackAttempt = p.attempt;
      return true;
    }
    if (p.routeLength >= MAX_HOPS || containsRelay(p, relayId)) return false;
    if (p.type == Type::Gps) { uint32_t gap; return cursor.gps(p.sequence, gap); }
    if (observedEvent && p.eventId != observedEvent && !newer(p.eventId, observedEvent))
      return false;
    if (observedEvent == p.eventId && sosAttempt && !newer(p.attempt, sosAttempt))
      return false;
    if (observedEvent != p.eventId) ackAttempt = 0;
    observedEvent = p.eventId; sosAttempt = p.attempt;
    return true;
  }
};

// Fixed, bounded TX queue. GPS replaces older pending GPS for the same node.
// SOS/ACK cannot be evicted by routine GPS; queue overflow is explicitly counted.
class TxQueue {
 public:
  static constexpr size_t CAPACITY = 32;
  uint32_t overflows = 0;
  bool put(const Packet &p, uint32_t at, uint32_t queuedAt = UINT32_MAX) {
    if (queuedAt == UINT32_MAX) queuedAt = at;
    Slot *empty = nullptr, *gpsVictim = nullptr, *statusVictim = nullptr;
    for (auto &s : slots_) {
      if (!s.used) { if (!empty) empty = &s; continue; }
      if (s.packet.type == Type::Gps) gpsVictim = &s;
      if (s.packet.type == Type::RelayStatus) statusVictim = &s;
      if (s.packet.nodeId != p.nodeId || s.packet.type != p.type) continue;
      if (latestOnly(p) || (s.packet.bootId == p.bootId &&
          s.packet.eventId == p.eventId && s.packet.attempt == p.attempt)) {
        if (latestOnly(p)) { s.packet = p; s.at = at; s.queuedAt = queuedAt; }
        return true;  // do not postpone a duplicate SOS/ACK already queued
      }
      if (s.packet.bootId != p.bootId || newer(p.eventId, s.packet.eventId) ||
          (p.eventId == s.packet.eventId && newer(p.attempt, s.packet.attempt))) {
        s.packet = p; s.at = at; s.queuedAt = queuedAt; return true;
      }
    }
    if (!empty && p.type != Type::RelayStatus) empty = statusVictim;
    if (!empty && p.type != Type::Gps && p.type != Type::RelayStatus) empty = gpsVictim;
    if (!empty) { ++overflows; return false; }
    empty->used = true; empty->packet = p; empty->at = at; empty->queuedAt = queuedAt; return true;
  }
  const Packet *peek(uint32_t now) {
    selected_ = nullptr;
    for (auto &s : slots_) {
      if (!s.used || !due(now, s.at)) continue;
      if (now - s.at > 15000) { s.used = false; continue; }
      if (!selected_ || priority(s.packet) > priority(selected_->packet) ||
          (priority(s.packet) == priority(selected_->packet) && newer(selected_->at, s.at)))
        selected_ = &s;
    }
    return selected_ ? &selected_->packet : nullptr;
  }
  void sent() { if (selected_) selected_->used = false; selected_ = nullptr; }
  bool empty() const {
    for (const auto &s : slots_) if (s.used) return false;
    return true;
  }
  uint32_t selectedAgeMs(uint32_t now) const { return selected_ ? now - selected_->queuedAt : 0; }
  void discardOldBoot(uint16_t node, uint32_t boot, bool relayStatus = false) {
    for (auto &s : slots_)
      if (s.used && s.packet.nodeId == node && s.packet.bootId != boot &&
          (s.packet.type == Type::RelayStatus) == relayStatus) s.used = false;
  }
 private:
  struct Slot { bool used = false; Packet packet{}; uint32_t at = 0, queuedAt = 0; };
  Slot slots_[CAPACITY]{};
  Slot *selected_ = nullptr;
  static bool latestOnly(const Packet &p) { return p.type == Type::Gps || p.type == Type::RelayStatus; }
  static int priority(const Packet &p) {
    return p.type == Type::SosAck ? 3 : p.type == Type::Sos ? 2 : p.type == Type::Gps ? 1 : 0;
  }
};

// Relay IDs must NEVER index the tracker array (IDs may overlap or exceed 254).
// Fixed capacity is explicit; full cache does not silently accept duplicates.
class RelayStatusCache {
 public:
  static constexpr size_t CAPACITY = 32;
  uint32_t dropped = 0, full = 0;
  bool isNew(const Packet &p) const {
    if (p.type != Type::RelayStatus) return false;
    for (const auto &s : slots_) {
      if (s.id != p.nodeId) continue;
      return p.bootId > s.boot || (p.bootId == s.boot && newer(p.sequence, s.sequence));
    }
    return true;
  }
  bool accept(const Packet &p) {
    if (!isNew(p)) { ++dropped; return false; }
    Slot *empty = nullptr;
    for (auto &s : slots_) {
      if (s.id == p.nodeId) { s.boot = p.bootId; s.sequence = p.sequence; return true; }
      if (!s.id && !empty) empty = &s;
    }
    if (!empty) { ++full; return false; }
    empty->id = p.nodeId; empty->boot = p.bootId; empty->sequence = p.sequence; return true;
  }
 private:
  struct Slot { uint16_t id = 0; uint32_t boot = 0, sequence = 0; };
  Slot slots_[CAPACITY]{};
};
}  // namespace RealProtocol
