// SPDX-License-Identifier: MIT
// The sections as the launcher's top tabs: one section shown at a time, the current tab filled
// with the surface line (mint stays for focus). The address keeps the section (#install), so a
// link can open one. Without JavaScript every section is shown, one under the other.
(function () {
	"use strict";
	var tabs = document.querySelectorAll(".tabs a[data-cat]");
	var pages = document.querySelectorAll("[data-pages] > .page");
	if (!tabs.length || !pages.length) return;

	function show(cat, scroll) {
		var page = document.getElementById(cat);
		if (!page || !page.classList.contains("page")) return false;
		Array.prototype.forEach.call(pages, function (p) { p.hidden = p !== page; });
		Array.prototype.forEach.call(tabs, function (a) {
			if (a.dataset.cat === cat) {
				a.setAttribute("aria-current", "true");
				// on a phone the tab row scrolls: keep the current tab in view, the page itself still
				var row = a.parentNode;
				if (row.scrollWidth > row.clientWidth) row.scrollLeft = a.offsetLeft - row.offsetLeft - (row.clientWidth - a.offsetWidth) / 2;
			} else a.removeAttribute("aria-current");
		});
		if (scroll) {
			window.scrollTo({ top: 0 });
			// the link that was followed may sit on the page just hidden: move focus to the new page
			var h = page.querySelector("h1, h2");
			if (h && page.contains(document.activeElement) === false) { h.tabIndex = -1; h.focus({ preventScroll: true }); }
		}
		return true;
	}
	Array.prototype.forEach.call(tabs, function (a) {
		a.addEventListener("click", function (e) {
			e.preventDefault();
			if (show(a.dataset.cat, true)) history.replaceState(null, "", "#" + a.dataset.cat);
		});
	});
	window.addEventListener("hashchange", function () { show(location.hash.slice(1), true); });
	if (!show((location.hash || "").slice(1), false)) show("home", false);
	// A link that opens a section (#install) would scroll the browser down to it, past the tabs.
	if (location.hash) window.addEventListener("load", function () { window.scrollTo({ top: 0 }); });
	document.documentElement.classList.add("tabs-live");
})();
