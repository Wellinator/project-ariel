// SPDX-License-Identifier: MIT
// Home's carousel of launcher captures: a scroll-snapped track (swipe, trackpad, arrow keys on
// the focused track) with the three screens named under it. Picking a name or an arrow scrolls
// to that capture; the scroll position decides which name is current. No autoplay. Without
// JavaScript the track still scrolls and the names stay as captions.
(function () {
	"use strict";
	var root = document.querySelector("[data-tour]");
	if (!root) return;
	var track = root.querySelector("[data-tour-track]");
	var slides = track.children;
	var names = root.querySelectorAll("[data-tour-go]");
	var steps = root.querySelectorAll("[data-tour-step]");
	var said = root.querySelector("[data-tour-said]");
	var still = window.matchMedia("(prefers-reduced-motion: reduce)");
	var asked = false;
	var now = 0;

	function go(i) {
		i = Math.max(0, Math.min(slides.length - 1, i));
		asked = true;
		track.scrollTo({ left: slides[i].offsetLeft - slides[0].offsetLeft, behavior: still.matches ? "auto" : "smooth" });
	}
	function mark(i) {
		now = i;
		Array.prototype.forEach.call(names, function (b, k) {
			if (k === i) b.setAttribute("aria-current", "true"); else b.removeAttribute("aria-current");
		});
		// aria-disabled, not disabled: the arrow that has focus keeps it at either end
		steps[0].setAttribute("aria-disabled", i === 0 ? "true" : "false");
		steps[1].setAttribute("aria-disabled", i === slides.length - 1 ? "true" : "false");
		if (asked && said) said.textContent = slides[i].getAttribute("aria-label");
		Array.prototype.forEach.call(slides, function (s, k) { s.setAttribute("aria-hidden", k === i ? "false" : "true"); });
	}
	function nearest() {
		var best = 0, x = track.scrollLeft + slides[0].offsetLeft;
		for (var k = 1; k < slides.length; k++) {
			if (Math.abs(slides[k].offsetLeft - x) < Math.abs(slides[best].offsetLeft - x)) best = k;
		}
		// at the end of the row (a narrow screen shows the last two at once) the last is current
		if (track.scrollLeft + track.clientWidth >= track.scrollWidth - 2) best = slides.length - 1;
		return best;
	}
	var pending = 0;
	track.addEventListener("scroll", function () {
		if (pending) return;
		pending = requestAnimationFrame(function () {
			pending = 0;
			var i = nearest();
			if (i !== now) mark(i);
		});
	}, { passive: true });
	Array.prototype.forEach.call(names, function (b) {
		b.addEventListener("click", function () { go(+b.dataset.tourGo); });
	});
	Array.prototype.forEach.call(steps, function (b) {
		b.addEventListener("click", function () {
			if (b.getAttribute("aria-disabled") !== "true") go(now + +b.dataset.tourStep);
		});
	});
	// a resize keeps the current capture in place
	window.addEventListener("resize", function () { track.scrollLeft = slides[now].offsetLeft - slides[0].offsetLeft; });
	mark(0);
	root.classList.add("tour-live");
})();
