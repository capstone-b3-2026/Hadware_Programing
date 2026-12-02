// Run only in the instrumented test browser. Observe the existing overlay.
(code => {
  const seen = new WeakSet();
  const scheduled = new WeakSet();
  const events = [];
  const labelMatches = card =>
    card.querySelector(".sos-text strong")?.textContent.trim().split(" — ")[0] === code &&
    card.querySelector(".sos-text span")?.textContent.trim().toLowerCase().startsWith("sos manual");

  function visible(card) {
    const rect = card.getBoundingClientRect();
    const style = getComputedStyle(card);
    return card.isConnected && document.visibilityState === "visible" &&
      style.display !== "none" && style.visibility === "visible" && Number(style.opacity) > 0 &&
      rect.width > 0 && rect.height > 0 && rect.right > 0 && rect.bottom > 0 &&
      rect.left < innerWidth && rect.top < innerHeight;
  }

  function targets() {
    return [...document.querySelectorAll(".sos-card[role=alert]:not(.warn)")].filter(labelMatches);
  }

  function scan() {
    for (const card of targets()) {
      if (seen.has(card) || scheduled.has(card) || !visible(card)) continue;
      scheduled.add(card);
      requestAnimationFrame(() => {
        scheduled.delete(card);
        if (!visible(card) || !labelMatches(card)) return;
        seen.add(card);
        if (events.length < 100) events.push(performance.now());
      });
    }
    requestAnimationFrame(scan);
  }

  window.__silacakSosSnapshot = () => ({
    now: performance.now(),
    origin: performance.timeOrigin,
    ready: document.visibilityState === "visible" && !!document.querySelector(".sos-stack"),
    previousAlarm: targets().some(visible),
    events: events.splice(0),
  });
  requestAnimationFrame(scan);
})
