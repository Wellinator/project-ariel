// SPDX-License-Identifier: MIT
// Home's FSR 3 comparison: a native range input over the two pictures moves the line between them
// (pointer, touch and keyboard come with it), and two buttons change between a close up at the
// 4K picture's own pixels and the whole picture made smaller. Without JavaScript the close up
// stays split in the middle, both halves named.
(function () {
	"use strict";
	var root = document.querySelector("[data-cmp]");
	if (!root) return;
	var frame = root.querySelector("[data-cmp-frame]");
	var range = root.querySelector("[data-cmp-range]");
	var views = root.querySelector("[data-cmp-views]");

	function line() {
		frame.style.setProperty("--at", range.value + "%");
		range.setAttribute("aria-valuetext", range.value + "% without FSR 3, " + (100 - range.value) + "% with it");
	}
	function view(name) {
		frame.dataset.view = name;
		root.querySelectorAll("[data-cmp-pic]").forEach(function (p) { p.hidden = p.dataset.cmpPic !== name; });
		views.querySelectorAll("button").forEach(function (b) { b.setAttribute("aria-pressed", b.dataset.cmpView === name ? "true" : "false"); });
	}
	// the line follows the pointer from anywhere on the picture: some browsers (iOS) only move a
	// range by its thumb. The input's own handling, where there is one, gives the same value
	function follow(e) {
		var r = frame.getBoundingClientRect();
		range.value = Math.round((e.clientX - r.left) / r.width * 100);
		line();
	}
	range.addEventListener("pointerdown", function (e) {
		if (e.button) return;
		range.setPointerCapture(e.pointerId);
		follow(e);
	});
	range.addEventListener("pointermove", function (e) { if (range.hasPointerCapture(e.pointerId)) follow(e); });
	range.addEventListener("input", line);
	views.addEventListener("click", function (e) {
		var b = e.target.closest("button");
		if (b) view(b.dataset.cmpView);
	});
	range.hidden = false;
	views.hidden = false;
	root.classList.add("cmp-live");
	line();
})();
