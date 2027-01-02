// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The Codeplug Editor page: a codeplug from a file or a radio, edited in tables and forms, saved to a file or
// written back to the radio. Everything runs in the page; the codeplug never leaves it unless the user puts it in a
// bug report (report.js). The working codeplug is kept in this browser (IndexedDB) so a reload doesn't lose edits.

import { SIZES, CHARS, SHEET_W, SHEET_H, getPixel, fontFromSheet, fontFromFace, sheetFromFont } from "../codeplug/font.js?v=90ee60945b";
import { h, t, ROOT, HOME, button, notice, download, progressBar, filePicker, num as fmtNum, date as fmtDate } from "../flasher/dom.js?v=90ee60945b";
import { FIELDS, GROUPS, STYLES, PRESET_ORDER, themeFrom, themeToJson, themeFromJson, drawPreview, to565, from565 } from "./themes.js?v=90ee60945b";
import { equal } from "../flasher/bytes.js?v=90ee60945b";
import { SerialStream, serialSupported, serialApi, RFOUNDRY_USB, CABLES, browserErrorKey, noDeviceChosen, knownRadioPort } from "../flasher/link.js?v=90ee60945b";
import { CodeplugImage, IDDB_HEADER, EDITOR_REGIONS, regionsFor } from "../codeplug/image.js?v=90ee60945b";
import { decode, encode, empty, remove, moveTo, validate, newChannel, newContact, numberAll, assignNumbers, followListen } from "../codeplug/model.js?v=90ee60945b";
import { LIMITS, decodeGeneral , muteCalls, muteListValid, MUTE_MAX, QUICK_NAMES, QUICK_LEN, quickReplyValid, CONTACTS_MAX,
	CONTACT_CALL, CONTACT_NAME, contactCallValid, contactNameValid, QTILES, FMP_MAX, FMP_NAME, fmpMhzValid,
	fmpNameValid, BG_W, BG_H } from "../codeplug/records.js?v=90ee60945b";
import { CpsSerial, TransportError, estimate, keepIdentity, IDENTITY, iddbRanges, idDbEnd } from "../codeplug/transport.js?v=90ee60945b";
import { FastError } from "../codeplug/fastlink.js?v=90ee60945b";
import { areaForWrite, isMenuKey, KEYS, RECORD_KEYS, SIG_HZ_MAX, SIG_HZ_UNIT, SIG_MS_MAX, SIG_STEPS } from "../codeplug/kv.js?v=90ee60945b";
import { toSerial, CLICK_WAIT_MS } from "../flasher/netmode.js?v=90ee60945b";
import { convert as convertDb, readHeader as dbHeader } from "../codeplug/iddb.js?v=90ee60945b";
import { convertIddb, fitIddb, eraseIddb, iddbEnd } from "../codeplug/sources/output.js?v=90ee60945b";
import { FakeCpsRadio } from "../codeplug/fakecps.js?v=90ee60945b";
import { Grid } from "./grid.js?v=90ee60945b";
import { History } from "./undo.js?v=90ee60945b";
import { adoptPowers } from "../codeplug/powers.js?v=90ee60945b";
import { bulkColumns, columns, channelForm, formDialog, membersDialog, refLabel, parseAreaKey, dmrHidden } from "./views.js?v=90ee60945b";
import { systemsTab, systemsShown, modeSettingsPart } from "./modesview.js?v=90ee60945b";
import { syncModes, countSecrets, withoutSecrets } from "../codeplug/channelmodes.js?v=90ee60945b";
import { openFile, saveBytes, tftpBytes, datedName, FileError, imageFrom, saveDraft, loadDraft, clearDraft, saveRadioImage, loadRadioImage } from "./files.js?v=90ee60945b";
import { extensions } from "./extensions.js?v=90ee60945b";
import "./parts.js?v=90ee60945b";
import * as diag from "../diag.js?v=90ee60945b";
import { initReporting, reportedLine } from "../report.js?v=90ee60945b";
import { updateFor } from "../flasher/version.js?v=90ee60945b";
import { fetchSettings, keepSettings, settingsRows } from "../codeplug/menusettings.js?v=90ee60945b";

// the tables only DMR uses: left out for a radio without DMR (views.js dmrHidden)
const DMR_TABS = ["contacts", "rxLists", "iddb"];
const TABS = ["radio", "themes", "keys", "channels", "zones", "contacts", "rxLists", "dtmfContacts", "aprs", "systems", "iddb", "problems"];
const TABLE_MAX = { channels: LIMITS.channels, zones: LIMITS.zones, contacts: LIMITS.contacts, rxLists: LIMITS.rxLists, dtmfContacts: LIMITS.dtmfContacts, aprs: LIMITS.aprs };

const S = {
	model: null,
	history: new History(),
	fileName: "codeplug",
	dirty: false,
	tab: "channels",
	grid: null,
	radios: [],
	conn: null,		// {transport, radio, image: the radio's bytes as last read or written, cable}
	lastRadioImage: null,	// the last connection's image, for a bug report after it closed
	areaSource: null,	// only a read/write on this connection establishes a settings merge baseline
	iddbChanged: false,
	sim: location.hash.startsWith("#sim"),		// #sim-foreign: a radio still holding stock data in its settings area
	filter: {},
};

const root = document.getElementById("editor");
const toolbar = h("div", { class: "ed-toolbar" });
const status = h("div", { class: "ed-status small muted", "aria-live": "polite" });
const tabs = h("nav", { class: "ed-tabs", role: "tablist", "aria-label": t("editor.tabs") });
const view = h("div", { class: "ed-view" });
const messages = h("div", { class: "ed-messages", "aria-live": "polite" });

// --- Model changes ---

function load(model, name, { fromRadio = false } = {}) {
	S.model = model;
	S.areaSource = fromRadio ? S.conn : null;
	S.fileName = name;
	S.history.reset();
	S.dirty = false;
	S.iddbChanged = false;
	S.iddbSkipped = null;
	if (!fromRadio && S.conn) S.conn.dbKnown = false;
	refresh();
	draftSoon();
}

// Run fn as one undoable change. A channel it left in a listen band (an import, a pasted RX) gets TX on RX in the same
// step, as decode gives a loaded one
function change(label, fn) {
	S.history.record(S.model, label);
	const r = fn();
	if (r === false) {
		S.history.cancel();
		return false;
	}
	for (const c of S.model.channels) followListen(c);
	S.dirty = true;
	refresh();
	draftSoon();
	return true;
}

let draftTimer = null;
function draftSoon() {
	clearTimeout(draftTimer);
	draftTimer = setTimeout(() => {
		try {
			saveDraft({ bytes: saveBytes(encode(S.model)), name: S.fileName, dirty: S.dirty, at: new Date().toISOString() });
		} catch {
			// an invalid model can't be encoded yet; the next change saves it
		}
	}, 800);
}

// report: a failure worth a bug report gets the way to make one
// report: the record of the error shown (diag.error's return): under the message, that it was sent automatically, or
// how to report it
function say(text, kind = "info", { report = null } = {}) {
	if (kind === "bad") diag.note(`shown: ${text}`);
	const n = h("div", { class: `notice ${kind}` }, h("p", {}, text));
	const line = report ? reportedLine(report) : null;
	if (line) n.append(line);
	const close = button("×", () => n.remove(), { quiet: true });
	close.setAttribute("aria-label", t("editor.dismiss"));
	n.prepend(close);
	close.classList.add("ed-dismiss");
	messages.replaceChildren(n);
}

// --- Rendering ---

function problems() {
	return validate(S.model, { bands: S.conn?.radio?.bands_hz || null, features: features() });
}

// The connected radio's firmware features (its probe), which say the channel modes it runs. Without a radio: those a
// site made for one radio names for it (radios.json features: RadioVibe Web's HA2 build), else null (every radio's)
function features() {
	if (S.conn) return S.conn.probe?.features ?? "";
	return S.radios.length === 1 && S.radios[0].features ? S.radios[0].features : null;
}

function refresh() {
	const p = problems();
	const errors = p.filter((x) => x.level === "error").length;
	renderToolbar(errors);
	const counts = {
		channels: S.model.channels.length, zones: S.model.zones.length, contacts: S.model.contacts.length,
		rxLists: S.model.rxLists.length, dtmfContacts: S.model.dtmfContacts.length, aprs: S.model.aprs.length,
		systems: S.model.systems?.length || 0, iddb: S.model.iddb?.count || 0, problems: p.length,
	};
	// the Systems tab only where a mode that has systems is offered, or the codeplug has systems; DMR's tables only
	// where the radio runs DMR, or with no radio connected
	const shown = TABS.filter((k) => (k !== "systems" || systemsShown(S.model, features())) && !(DMR_TABS.includes(k) && dmrHidden(S.model, features())));
	if (!shown.includes(S.tab)) {
		S.tab = "channels";
		S.grid = null;
	}
	tabs.replaceChildren(...shown.map((k) => {
		const b = h("button", { type: "button", role: "tab", "aria-selected": String(S.tab === k), class: k === "problems" && errors ? "has-errors" : "",
			onclick: () => show(k) }, t(`editor.tab.${k}`), k in counts && k !== "radio" && k !== "themes" && k !== "keys" ? h("span", { class: "ed-count" }, String(counts[k])) : null);
		return b;
	}));
	const conn = S.conn ? t("editor.status.connected", { radio: S.conn.radio.name }) : "";
	status.textContent = [S.fileName, S.dirty ? t("editor.status.unsaved") : t("editor.status.saved"), conn].filter(Boolean).join(" · ");
	renderView(p);
}

function show(tab) {
	S.tab = tab;
	S.grid = null;
	refresh();
}

function renderToolbar(errors) {
	const save = h("details", { class: "ed-menu" }, h("summary", { class: "btn" }, t("editor.save")),
		h("div", { class: "ed-menu-list" },
			button(t("editor.save.bin"), () => saveFile("bin")),
			button(t("editor.save.tftp"), () => saveFile("tftp")),
			...extensions.saveItems(api()).map(([label, fn]) => button(label, fn))));
	save.addEventListener("click", (e) => {
		if (e.target.closest(".ed-menu-list button")) save.open = false;
	});
	const input = h("input", { type: "file", accept: ".bin,.zip,.yaml,.yml,.csv,.txt,.json", hidden: true, onchange: async () => {
		const f = input.files?.[0];
		input.value = "";
		if (f) await openPicked(f.name, new Uint8Array(await f.arrayBuffer()));
	} });
	toolbar.replaceChildren(
		h("div", { class: "ed-group" },
			button(t("editor.new"), newCodeplug),
			button(t("editor.open"), () => input.click()), input,
			save),
		h("div", { class: "ed-group" },
			button(t("editor.read"), readRadio),
			button(t("editor.write"), writeRadio, { primary: true })),
		h("div", { class: "ed-group" },
			button(t("editor.undo"), undo, { disabled: !S.history.canUndo, quiet: true }),
			button(t("editor.redo"), redo, { disabled: !S.history.canRedo, quiet: true })),
	);
}

// The form tabs are made again on every change: the field that had focus (by its id) gets it back, so typing and Tab
// go on where they were
// A text box keeps what is being typed in it (not yet a change) and its caret
function focusState() {
	const a = document.activeElement;
	if (!a?.id) return null;
	const text = a.tagName === "INPUT" && a.type === "text";
	return { id: a.id, value: text ? a.value : null, at: text ? a.selectionStart : null };
}
function focusBack(f) {
	const el = f ? document.getElementById(f.id) : null;
	if (!el) return;
	if (f.value !== null && el.value !== f.value) el.value = f.value;
	if (el !== document.activeElement) el.focus();
	if (f.at !== null) el.setSelectionRange(f.at, f.at);
}
function keepFocus(make) {
	const f = focusState();
	view.replaceChildren(make());
	focusBack(f);
}

function renderView(p) {
	const tab = S.tab;
	if (tab === "radio") return keepFocus(() => radioTab());
	if (tab === "themes") return keepFocus(() => radioTab("themes"));
	if (tab === "keys") return keepFocus(() => radioTab("keys"));
	// APRS: the radio's APRS settings above the list, made again with every refresh (an undo, a radio read)
	const focus = tab === "aprs" ? focusState() : null;
	const panel = tab === "aprs" ? radioTab("aprs") : null;
	const refocus = () => focusBack(focus);
	if (tab === "iddb") return view.replaceChildren(extensions.iddbTab(api()));
	if (tab === "systems") return view.replaceChildren(systemsTab(api(), features()));
	if (tab === "problems") return view.replaceChildren(problemsTab(p));
	// a table: keep the grid (focus, sort, selection) when only its rows changed, not when its columns did (a radio
	// without DMR connected, or a DMR channel added)
	const shape = columns(tab, S.model, t, { features: features() }).map((c) => c.key).join(",");
	if (S.grid && S.grid.table === tab && S.grid.shape === shape) {
		S.grid.g.setRows(S.model[tab]);
		S.grid.update();
		const old = view.querySelector(".ed-aprs-settings");
		if (panel && old) old.replaceWith(panel);
		refocus();
		return;
	}
	const g = new Grid({
		columns: columns(tab, S.model, t, { features: features() }), rows: S.model[tab], t, empty: t(`editor.empty.${tab}`),
		onChange: (row, col, value) => {
			let err = null;
			change(t("editor.undo.edit"), () => {
				err = col.set(row, value);
				return err ? false : undefined;
			});
			return err;
		},
		onSelect: () => S.grid?.update(),
		onOpen: tab === "channels" || tab === "zones" || tab === "rxLists" ? (r) => openRecord(tab, r) : null,
	});
	g.filter = S.filter[tab] || "";
	g.render();
	const filter = h("input", { type: "search", class: "ed-filter", placeholder: t("editor.filter"), "aria-label": t("editor.filter"), value: g.filter,
		oninput: (e) => {
			S.filter[tab] = e.target.value;
			g.setFilter(e.target.value);
		} });
	const actions = h("div", { class: "ed-actions" });
	const update = () => actions.replaceChildren(...tableActions(tab, g));
	S.grid = { table: tab, shape, g, update };
	update();
	view.replaceChildren(...(panel ? [panel] : []), h("div", { class: "ed-bar" }, actions, filter), g.el);
	refocus();
}

function tableActions(tab, g) {
	const sel = g.selection();
	const full = S.model[tab].length >= TABLE_MAX[tab];
	const numbered = tab !== "zones";
	const out = [
		// first, so it sits above the row checkboxes it acts on; not on a table with nothing it can set (zones, RX lists)
		bulkColumns(tab, S.model, t, { features: features() }).length ? button(sel.length ? t("editor.bulk_edit_n", { n: sel.length }) : t("editor.bulk_edit"), () => bulkSet(tab, g), { disabled: sel.length < 2 }) : null,
		button(t("editor.add"), () => addRecord(tab, g), { disabled: full }),
		button(t("editor.duplicate"), () => duplicate(tab, g), { disabled: full || !g.targets().length }),
		button(t("editor.delete"), () => del(tab, g), { disabled: !g.targets().length, danger: true }),
		button(t("editor.move_up"), () => move(tab, g, -1), { disabled: !g.targets().length, quiet: true }),
		button(t("editor.move_down"), () => move(tab, g, 1), { disabled: !g.targets().length, quiet: true }),
		button(t("editor.move_to"), () => moveToDialog(tab, g), { disabled: !g.targets().length, quiet: true }),
	].filter(Boolean);
	if (numbered) out.push(button(t("editor.renumber"), () => renumber(tab), { quiet: true }));
	out.push(...extensions.tableActions(tab, api()));
	return out;
}

// --- Table actions ---

function blank(tab) {
	const n = (base) => {
		const names = new Set(S.model[tab].map((x) => x.name));
		let i = S.model[tab].length + 1;
		while (names.has(`${base} ${i}`)) i++;
		return `${base} ${i}`;
	};
	switch (tab) {
	case "channels": return newChannel({ name: n(t("editor.new.channel")) });
	case "contacts": return newContact({ name: n(t("editor.new.contact")), id: 9 });
	case "zones": return { name: n(t("editor.new.zone")), channels: [] };
	case "rxLists": return { number: null, name: n(t("editor.new.rx_list")), contacts: [] };
	case "dtmfContacts": return { number: null, name: n(t("editor.new.dtmf")), code: "0" };
	case "aprs": return { number: null, name: "APRS", ssid: 7, lat: 0, lon: 0, path1: "WIDE1-1", path2: "", symTable: "/", symCode: ">", comment: "", txHz: 0, baud300: false, useFixed: false, qsy: false, silent: false, ambiguity: 0 };
	}
}

function addRecord(tab, g) {
	const r = blank(tab);
	change(t("editor.undo.add"), () => {
		S.model[tab].push(r);
		if (tab !== "zones") assignNumbers(S.model[tab], TABLE_MAX[tab]);
	});
	g.focusRow(r);
	if (tab === "zones" || tab === "rxLists") openRecord(tab, r);
}

function duplicate(tab, g) {
	const src = g.targets();
	const room = TABLE_MAX[tab] - S.model[tab].length;
	change(t("editor.undo.duplicate"), () => {
		for (const r of src.slice(0, room)) {
			const c = { ...r, number: null, name: (r.name + " +").slice(0, tab === "aprs" ? LIMITS.aprsName : LIMITS.name) };
			for (const k of Object.keys(c)) if (Array.isArray(c[k])) c[k] = c[k].slice();
			S.model[tab].push(c);
		}
		if (tab !== "zones") assignNumbers(S.model[tab], TABLE_MAX[tab]);
	});
}

function del(tab, g) {
	const items = g.targets();
	if (!items.length) return;
	const go = () => change(t("editor.undo.delete"), () => remove(S.model, tab, items));
	if (items.length === 1) return go();
	confirmDialog(t("editor.delete_confirm", { n: items.length }), t("editor.delete"), go);
}

function move(tab, g, d) {
	const items = g.targets();
	change(t("editor.undo.move"), () => {
		if (tab === "zones") {
			const list = S.model.zones;
			const idx = items.map((x) => list.indexOf(x)).sort((a, b) => (d < 0 ? a - b : b - a));
			for (const i of idx) {
				const j = i + d;
				if (j < 0 || j >= list.length || items.includes(list[j])) continue;
				[list[i], list[j]] = [list[j], list[i]];
			}
			return;
		}
		// numbered records swap numbers with their neighbor in number order
		const list = [...S.model[tab]].sort((a, b) => a.number - b.number);
		const idx = items.map((x) => list.indexOf(x)).sort((a, b) => (d < 0 ? a - b : b - a));
		for (const i of idx) {
			const j = i + d;
			if (j < 0 || j >= list.length || items.includes(list[j])) continue;
			[list[i].number, list[j].number] = [list[j].number, list[i].number];
			[list[i], list[j]] = [list[j], list[i]];
		}
		S.model[tab].sort((a, b) => a.number - b.number);
	});
	g.sort = null;
	g.render();
}

// The targets to a number (a zone has none: its place in the list), as one block and one undo step
function moveToDialog(tab, g) {
	const items = g.targets(), list = S.model[tab], zones = tab === "zones";
	const places = zones ? list.map((_, i) => i + 1) : list.map((r) => r.number);
	const max = Math.max(...places);
	const input = h("input", { type: "number", min: "1", max: String(max), value: String(Math.min(...items.map((r) => places[list.indexOf(r)]))) });
	const errs = h("p", { class: "notice bad", hidden: true });
	const go = (close) => {
		const at = Number(input.value);
		if (!Number.isInteger(at) || at < 1 || at > max) {
			errs.textContent = t("editor.err.range", { min: 1, max });
			errs.hidden = false;
			return;
		}
		close();
		change(t("editor.undo.move"), () => moveTo(S.model, tab, items, at));
		g.sort = null;
		g.render();
		g.focusRow(items[0]);
	};
	const d = dialog(t("editor.move_to"), [h("label", {}, t(zones ? "editor.move_to_place" : "editor.move_to_number"), " ", input),
		h("p", { class: "small muted" }, t("editor.move_to_help")), errs], t("editor.undo.move"), go);
	input.addEventListener("keydown", (e) => {
		if (e.key !== "Enter") return;
		e.preventDefault();
		go(() => d.close());
	});
	input.select();
}

function renumber(tab) {
	change(t("editor.undo.renumber"), () => {
		const list = [...S.model[tab]].sort((a, b) => a.number - b.number);
		list.forEach((r, i) => (r.number = i + 1));
		S.model[tab] = list;
	});
}

function bulkSet(tab, g) {
	const rows = g.selection();
	const cols = bulkColumns(tab, S.model, t, { features: features() });
	if (!cols.length) return;
	const pickCol = h("select", {}, ...cols.map((c, i) => h("option", { value: String(i) }, c.label)));
	const slot = h("div");
	const errs = h("p", { class: "notice bad", hidden: true });
	let input;
	const fill = () => {
		const c = cols[pickCol.selectedIndex];
		if (c.type === "select") {
			const opts = c.options(rows[0]);
			input = h("select", {}, ...opts.map(([, label], i) => h("option", { value: String(i) }, label)));
			input._opts = opts;
		} else if (c.type === "bool") {
			input = h("select", {}, h("option", { value: "1" }, t("editor.yes")), h("option", { value: "0" }, t("editor.no")));
		} else input = h("input", { type: "text" });
		slot.replaceChildren(h("label", {}, t("editor.value"), input));
	};
	pickCol.addEventListener("change", fill);
	fill();
	dialog(t("editor.bulk_edit_n", { n: rows.length }), [h("label", {}, t("editor.field"), pickCol), slot, errs], t("editor.apply"), (close) => {
		const c = cols[pickCol.selectedIndex];
		const v = c.type === "select" ? input._opts[input.selectedIndex][0] : c.type === "bool" ? input.value === "1" : input.value;
		let err = null;
		change(t("editor.undo.edit"), () => {
			for (const r of rows) {
				err = c.set(r, v);
				if (err) return false;
			}
		});
		if (err) {
			errs.hidden = false;
			errs.textContent = err;
			return;
		}
		close();
	});
}

function openRecord(tab, r) {
	if (tab === "channels") {
		// a channel of a kind keeps its stand-in record (channelmodes.js syncModes), whatever the form's hidden fields hold
		formDialog(t("editor.channel_title", { name: r.name }), channelForm(S.model, t, { features: features() }), r, t, (work) => change(t("editor.undo.edit"), () => {
			Object.assign(r, work);
			syncModes(S.model);
		}));
	} else if (tab === "zones") {
		membersDialog(t("editor.zone_title", { name: r.name }), r.channels, [...S.model.channels].sort((a, b) => a.number - b.number), LIMITS.zoneChannels, t,
			(c) => `${c.number} · ${c.name}`, (list) => change(t("editor.undo.edit"), () => (r.channels = list)));
	} else if (tab === "rxLists") {
		membersDialog(t("editor.rx_list_title", { name: r.name }), r.contacts, S.model.contacts.filter((c) => c.type === "group"), LIMITS.rxListContacts, t,
			(c) => `${c.name} (${c.id})`, (list) => change(t("editor.undo.edit"), () => (r.contacts = list)));
	}
}

// --- The radio's theme from the page's (a skin such as RadioVibe's sets <html data-theme>): the radio's own theme of
// the same look, the Theme setting's value (codeplug-settings.md, key 0x000A). "Current visual theme" keeps following
// the page while it is chosen: switching the page's theme changes the setting, as one undoable edit ---

const PAGE_THEMES = { vapor: 4, desktop95: 5, pager: 6, xp: 7, obsidian: 8, nightdrive: 11, hifi: 12 };
const FOLLOW_KEY = "editor-theme-follow";
function pageTheme() {
	const v = PAGE_THEMES[document.documentElement.dataset.theme];
	return v === undefined ? null : v;
}
function followingPage() {
	try { return localStorage.getItem(FOLLOW_KEY) === "1"; } catch { return false; }
}
function setFollowing(on) {
	try { localStorage.setItem(FOLLOW_KEY, on ? "1" : "0"); } catch { /* storage refused: for this visit only */ }
}
if (typeof MutationObserver !== "undefined" && typeof document !== "undefined") {
	new MutationObserver(() => {
		const v = pageTheme();
		if (!S.model || v === null) return;
		if (followingPage() && S.model.general?.theme != null && S.model.general.theme !== v)
			change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, theme: v }));
		else refresh();	// the option's name says the page's theme
	}).observe(document.documentElement, { attributes: true, attributeFilter: ["data-theme"] });
}

// --- Boot pictures: RGB565 little endian, as the radio keeps them (records.js) ---

const BG_COLOR_KEY = 0x0082, BG_DIM_KEY = 0x0083;	// core/ui/ui_setkeys.c UI_SET_BG_COLOR, _DIM

function rgb565Image(ctx, px, w, h) {
	const data = ctx.createImageData(w, h);
	for (let i = 0; i < w * h; i++) {
		const v = px[2 * i] | (px[2 * i + 1] << 8);
		data.data.set([(v >> 11) * 255 / 31, ((v >> 5) & 63) * 255 / 63, (v & 31) * 255 / 31, 255], 4 * i);
	}
	return data;
}

// A picture file's bytes as w x h RGB565: scaled to cover the panel, the rest cropped evenly
// The sizes a font being loaded replaces (bits, SIZES)
let fontSizes = 0x0F;

// A .png is the designer sheet; anything else is a font file the browser can load
async function readFont(bytes, wanted) {
	const canvas = document.createElement("canvas");
	const ctx = canvas.getContext("2d", { willReadFrequently: true });
	if (bytes[0] === 0x89 && bytes[1] === 0x50) {
		const bmp = await createImageBitmap(new Blob([bytes]), { colorSpaceConversion: "none", premultiplyAlpha: "none" });
		if (bmp.width !== SHEET_W || bmp.height !== SHEET_H) throw new Error("sheet size");
		canvas.width = SHEET_W;
		canvas.height = SHEET_H;
		ctx.drawImage(bmp, 0, 0);
		return fontFromSheet(ctx.getImageData(0, 0, SHEET_W, SHEET_H).data, wanted);
	}
	const face = new FontFace("rv-user-font", bytes.slice().buffer);
	await face.load();
	document.fonts.add(face);
	try {
		return fontFromFace(ctx, "rv-user-font", wanted);
	} finally {
		document.fonts.delete(face);
	}
}

// A line of sample text in each size the font holds
function fontPreview(font) {
	const lines = SIZES.map((size, i) => ({ size, i })).filter(({ i }) => font.sizes & (1 << i));
	const samples = ["Valley rpt 147.060", "The quick brown fox", "abcdefg 0123456789"];
	const W = 232, H = lines.reduce((n, { size }) => n + size[1] + 3, 3);
	const c = h("canvas", { width: String(W), height: String(H), "aria-label": t("editor.font.title") });
	c.style.cssText = `width:${W * 2}px;max-width:100%;image-rendering:pixelated`;
	const ctx = c.getContext("2d");
	ctx.fillStyle = "#000";
	ctx.fillRect(0, 0, W, H);
	ctx.fillStyle = "#fff";
	let y = 3;
	for (const { size: [w, hh], i } of lines) {
		const text = samples[i % samples.length];
		for (let k = 0; k < text.length && 3 + (k + 1) * w <= W; k++) {
			const n = CHARS.indexOf(text[k]);
			for (let py = 0; py < hh; py++) for (let px = 0; px < w; px++) if (getPixel(font.data, i, n, px, py)) ctx.fillRect(3 + k * w + px, y + py, 1, 1);
		}
		y += hh + 3;
	}
	return c;
}

function saveSheet(font) {
	const c = document.createElement("canvas");
	c.width = SHEET_W;
	c.height = SHEET_H;
	c.getContext("2d").putImageData(new ImageData(sheetFromFont(font), SHEET_W, SHEET_H), 0, 0);
	c.toBlob(async (blob) => download("radiovibe-font.png", new Uint8Array(await blob.arrayBuffer()), "image/png"));
}

async function pictureToRgb565(bytes, w, h) {
	const bmp = await createImageBitmap(new Blob([bytes]));
	const c = document.createElement("canvas");
	c.width = w;
	c.height = h;
	const x = c.getContext("2d");
	const scale = Math.max(w / bmp.width, h / bmp.height);
	const dw = bmp.width * scale, dh = bmp.height * scale;
	x.drawImage(bmp, (w - dw) / 2, (h - dh) / 2, dw, dh);
	const rgba = x.getImageData(0, 0, w, h).data;
	const px = new Uint8Array(w * h * 2);
	for (let i = 0; i < w * h; i++) {
		const v = ((rgba[4 * i] >> 3) << 11) | ((rgba[4 * i + 1] >> 2) << 5) | (rgba[4 * i + 2] >> 3);
		px[2 * i] = v & 0xFF;
		px[2 * i + 1] = v >> 8;
	}
	return px;
}

// The ready-made boot pictures (data/boot-presets.json: [{id, name, src}], src from the site's root), each as the
// panel's RGB565; none when the file isn't there. Loaded once, the Radio tab drawn again after
function loadBootPresets(w, h) {
	S.bootPresets = null;	// loading
	(async () => {
		const out = [];
		try {
			const r = await fetch(`${ROOT}data/boot-presets.json`);
			const list = r.ok ? await r.json() : [];
			for (const p of list) {
				const bytes = new Uint8Array(await (await fetch(`${ROOT}${p.src}`)).arrayBuffer());
				out.push({ id: p.id, name: p.name, w, h, px: await pictureToRgb565(bytes, w, h) });
			}
		} catch (e) {
			diag.note("boot presets not loaded", String(e?.message || e));
		}
		S.bootPresets = out;
		if (S.tab === "radio" || S.tab === "themes") refresh();
	})();
}

// --- Radio tab: the radio-wide settings ---

function radioTab(section = "radio") {
	const g = S.model.general;
	// a radio without DMR (views.js dmrHidden): the DMR ID, hang times, data service and call end tone are left out
	const noDmr = dmrHidden(S.model, features());
	const dmrOnly = (el) => (noDmr ? null : el);
	const field = (key, label, max, help, parse) => {
		const input = h("input", { type: "text", value: g[key] ?? "", maxlength: max, id: "g-" + key, spellcheck: "false" });
		const err = h("span", { class: "small ed-err" });
		input.addEventListener("change", () => {
			const res = parse(input.value);
			if (res.error) {
				err.textContent = res.error;
				return;
			}
			err.textContent = "";
			change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, [key]: res.value }));
		});
		return h("div", { class: "form-row" }, h("label", { for: "g-" + key }, label), input, help ? h("span", { class: "small muted" }, help) : null, err);
	};
	const text = (max) => (v) => (v.length > max ? { error: t("editor.err.too_long", { max }) } : { value: v });
	const num = (lo, hi) => (v) => {
		const n = Number(v.trim() || 0);
		return Number.isInteger(n) && n >= lo && n <= hi ? { value: n } : { error: t("editor.err.range", { min: lo, max: hi }) };
	};
	// a number kept as a key of the settings area (kv.js KEYS): the row gives its range, empty is an absent key
	const areaKey = (name) => (v) => parseAreaKey(KEYS.find((row) => row.name === name), v, t);
	// The radio's own value of a key (kv.js KEYS def), as its row names it, before the row's help: "Default: On. ..."
	const defaultNote = (key, name, help) => {
		const def = KEYS.find((row) => row.name === key)?.def;
		const text = def === undefined ? null : t("editor.general.default_is", { value: name(def) });
		return text || help ? h("span", { class: "small muted" }, [text, help].filter(Boolean).join(" ")) : null;
	};
	// A setting's select: the factory value marked "(Default)" in the list. It shows the codeplug's value, or without
	// one the connected radio's (onRadio), else the factory value. Picking a value always writes it, the factory one
	// too: an absent key leaves the radio as it is, so leaving it absent would never change a radio set otherwise
	// (alpha 108 did that, and Off never reached a radio showing On). Without a known default, the old Default entry
	// (an absent key) stays. opts: [value, text]; set(value, or null for that entry)
	const defSelect = (id, opts, now, def, set, onRadio = null) => {
		const known = def != null && opts.some(([v]) => v === def);
		const shown = now ?? (onRadio != null && opts.some(([v]) => v === onRadio) ? onRadio : null);
		const list = shown == null || opts.some(([v]) => v === shown) ? opts : [[shown, String(shown)], ...opts];
		const sel = h("select", { id }, known ? null : h("option", { value: "" }, t("editor.general.not_set")),
			...list.map(([v, text]) => h("option", { value: String(v) }, known && v === def ? t("editor.general.is_default", { value: text }) : text)));
		sel.value = shown == null ? (known ? String(def) : "") : String(shown);
		sel.addEventListener("change", () => {
			set(sel.value === "" ? null : list.find(([v]) => String(v) === sel.value)?.[0] ?? null);
		});
		return sel;
	};
	// a bool kept as a key of the settings area: On or Off, the radio's own one marked (Default)
	const onOff = (key, label, help = null) => {
		const def = KEYS.find((row) => row.name === key)?.def;
		const sel = defSelect("g-" + key, [[true, t("editor.general.on")], [false, t("editor.general.off")]],
			g[key] == null ? null : !!g[key], def == null ? null : !!def,
			(v) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, [key]: v })));
		return h("div", { class: "form-row" }, h("label", { for: "g-" + key }, label), sel,
			defaultNote(key, (v) => t(v ? "editor.general.on" : "editor.general.off"), help));
	};
	// a number kept as a key of the settings area, picked from the values the radio's menu offers: Default (an absent
	// key, the radio keeps its own) or one of them; a value the menu doesn't list (set some other way) is kept as it is
	const choice = (key, label, options) => {
		const sel = defSelect("g-" + key, options, g[key] ?? null, KEYS.find((row) => row.name === key)?.def ?? null,
			(v) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, [key]: v })));
		return h("div", { class: "form-row" }, h("label", { for: "g-" + key }, label), sel,
			defaultNote(key, (v) => options.find(([o]) => o === v)?.[1] ?? String(v), null));
	};
	// Theme: the radio's themes, and, on a page with a theme of its own, the one of the same look
	const themeRow = () => {
		const opts = [4, 5, 7, 8, 11, 12, 9, 6, 0, 1, 2].map((v) => [v, t(`editor.pref.theme.${v}`)]);
		const pv = pageTheme(), now = g.theme === 3 ? 11 : g.theme;	// 3, the retired Night (red): Night Drive
		const page = pv !== null && followingPage() && now === pv;
		// the radio's own theme marked (Default): an absent key reads as it, and picking it leaves the key absent
		const def = KEYS.find((row) => row.name === "theme")?.def;
		const sel = h("select", { id: "g-theme" },
			pv !== null ? h("option", { value: "page" }, t("editor.pref.theme.page", { name: t(`editor.pref.theme.${pv}`) })) : null,
			...(now == null || opts.some(([v]) => v === now) ? opts : [[now, String(now)], ...opts])
				.map(([v, text]) => h("option", { value: String(v) }, v === def ? t("editor.general.is_default", { value: text }) : text)));
		sel.value = page ? "page" : String(now ?? def);
		sel.addEventListener("change", () => {
			setFollowing(sel.value === "page");
			const v = sel.value === "page" ? pageTheme() : Number(sel.value);	// written, the factory theme too (defSelect)
			change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, theme: v }));
		});
		return h("div", { class: "form-row" }, h("label", { for: "g-theme" }, t("editor.pref.theme")), sel,
			defaultNote("theme", (v) => t(`editor.pref.theme.${v}`), pv !== null ? t("editor.pref.theme.page_help") : null));
	};
	const range = (lo, hi, step = 1, unit = "") => Array.from({ length: Math.floor((hi - lo) / step) + 1 }, (_, i) => [lo + i * step, `${lo + i * step}${unit}`]);
	const dur = (sec) => (sec === 0 ? t("editor.pref.off") : sec % 60 ? `${sec} s` : `${sec / 60} min`);
	const tz = (q) => `UTC${q < 0 ? "-" : "+"}${String(Math.floor(Math.abs(q) / 4)).padStart(2, "0")}:${String(Math.abs(q) % 4 * 15).padStart(2, "0")}`;
	const prefGroup = (title, ...rows) => [h("h4", { class: "pref-title" }, t(title)), h("div", { class: "form-grid ed-radio-form" }, ...rows)];
	// The side keys (records.js decodeSideKeys): what each reassignable key does on a press and a long press, as Settings
	// > Keys on the radio. The keys are the connected radio's, or the one radio this page knows
	const radio = S.conn?.radio || (S.radios.length === 1 ? S.radios[0] : null);
	const has = (f) => features() === null || String(features()).split(",").includes(f);
	// keyfn_t (core/input/keyassign.h) in the radio menu's order: a press may not raise an emergency, a long press not hold
	// the monitor or a tone burst
	const FN_PRESS = [0, 1, 2, 3, 4, 5, 6, 7, 20, 21, 22, 11, 13, 18, 14, 17, 12, 19, 16, 15, 23, 24, 25];
	const FN_HOLD = [0, 1, 3, 4, 5, 6, 7, 20, 21, 22, 8, 11, 13, 14, 17, 12, 19, 16, 15, 23, 24, 25];
	// Call back, TG name / number and Emergency only where the radio runs DMR; Rooms only with YSF; Send APRS beacon
	// only where the radio sends APRS over FM; Spectrum only where the build has the spectrum analyzer
	const fnShown = (f) => ([8, 12, 19].includes(f) ? has("DMR") : f === 23 ? has("YSF") : f === 24 ? has("APRS_AFSK") :
		f === 25 ? has("SPECTRUM") : true);
	const keysPart = () => {
		// the side keys, then the keys programmable on Home (their functions there only; Monitor and Tone burst need
		// a key of their own), some on their hold only
		const side = radio?.side_keys?.length ? radio.side_keys : null;
		if (!side) return [];
		const names = [...side, ...(radio.home_keys || [])];
		const holdOnly = new Set(radio.hold_only_keys || []);
		const homeOk = (f) => f !== 2 && f !== 18;
		const keys = g.sideKeys || [];
		const pick = (k, slot, list) => {
			if (slot === "press" && holdOnly.has(names[k])) return null;
			const now = keys[k]?.[slot] ?? 0;
			const opts = list.filter(fnShown).filter((f) => k < side.length || homeOk(f));
			if (!opts.includes(now)) opts.push(now);
			// what Default does on this key (radios.json key_defaults: the build's keymap), shown as that function
			const def = radio.key_defaults?.[names[k]]?.[slot];
			const sel = h("select", { id: `g-key-${k}-${slot}` }, ...opts.map((f) => h("option", { value: String(f) },
				f === 0 && def ? t("editor.general.is_default", { value: def }) : t(`editor.keyfn.${f}`))));
			sel.value = String(now);
			sel.addEventListener("change", () => change(t("editor.undo.edit"), () => {
				const next = Array.from({ length: 9 }, (_, i) => ({ press: keys[i]?.press ?? 0, hold: keys[i]?.hold ?? 0 }));
				next[k] = { ...next[k], [slot]: Number(sel.value) };
				S.model.general = { ...S.model.general, sideKeys: next };
			}));
			return h("div", { class: "form-row" }, h("label", { for: sel.id }, `${names[k]} · ${t(`editor.keys.${slot}`)}`), sel,
				def ? h("span", { class: "small muted" }, t("editor.general.default_is", { value: def })) : null);
		};
		return [h("h3", {}, t("editor.keys.title")), h("p", { class: "small muted" }, t("editor.keys.help")),
			h("div", { class: "form-grid ed-radio-form keys-form" }, ...names.flatMap((_, k) => [pick(k, "press", FN_PRESS), pick(k, "hold", FN_HOLD)])),
			radio.home_keys?.length ? h("p", { class: "small muted" }, t("editor.keys.home_help")) : null];
	};
	// The quick menu's tiles (records.js QTILES_KEY): a function on each of keys 1..9 of the * menu, Default the radio's
	// own there (radios.json quick_defaults, where a site names them). Functions the build lacks aren't offered
	const QFN_SHOWN = (f) => (f === 10 ? has("BT") : f === 11 ? has("GPS") : f === 14 ? has("SPECTRUM") : f === 15 ? has("APRS_AFSK") : true);
	const QFN_ORDER = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16];
	const quickPart = () => {
		const tiles = g.quickTiles || Array(QTILES).fill(0);
		const pick = (i) => {
			const now = tiles[i] ?? 0;
			const opts = QFN_ORDER.filter(QFN_SHOWN);
			if (!opts.includes(now)) opts.push(now);
			const def = radio?.quick_defaults?.[i];
			const sel = h("select", { id: `g-qtile-${i}` }, ...opts.map((f) => h("option", { value: String(f) },
				f === 0 && def ? t("editor.general.is_default", { value: def }) : t(`editor.qfn.${f}`))));
			sel.value = String(now);
			sel.addEventListener("change", () => change(t("editor.undo.edit"), () => {
				const next = [...tiles];
				next[i] = Number(sel.value);
				S.model.general = { ...S.model.general, quickTiles: next };
			}));
			return h("div", { class: "form-row" }, h("label", { for: sel.id }, t("editor.quick.tile", { n: i + 1 })), sel,
				def ? h("span", { class: "small muted" }, t("editor.general.default_is", { value: def })) : null);
		};
		return [h("h3", {}, t("editor.quick.title")), h("p", { class: "small muted" }, t("editor.quick.help")),
			h("div", { class: "form-grid ed-radio-form keys-form" }, ...Array.from({ length: QTILES }, (_, i) => pick(i)))];
	};
	// The boot picture (records.js decodeBootImage): the radio shows it in place of its logo at power-on. Ready-made
	// pictures (data/boot-presets.json, a distribution's own: none in RadioFoundry's) live here in the editor, not on the
	// radio; a custom picture is cropped to fill the panel. Either is kept as RGB565
	const bootPart = () => {
		if (!radio?.boot_image) return [];
		const [W, H] = String(radio.gallery || "160x128").split("x").map(Number);
		const img = g.bootImage;
		const presets = (S.bootPresets || []).filter((p) => p.w === W && p.h === H);
		if (S.bootPresets === undefined) loadBootPresets(W, H);
		const same = (a, b) => !!a && !!b && a.length === b.length && a.every((v, i) => v === b[i]);
		const chosen = !img ? "none" : presets.find((p) => same(p.px, img.px))?.id || "custom";
		const put = (next) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, bootImage: next }));
		const thumb = (px, tw, th) => {
			const c = h("canvas", { width: String(tw), height: String(th), class: "boot-thumb" });
			if (px) c.getContext("2d").putImageData(rgb565Image(c.getContext("2d"), px, tw, th), 0, 0);
			return c;
		};
		const card = (id, label, picture, onPick) => {
			const b = h("button", { type: "button", class: "boot-card", "aria-pressed": String(chosen === id), onclick: onPick },
				picture, h("span", {}, label));
			return b;
		};
		const custom = async (f) => {
			try {
				put({ w: W, h: H, px: await pictureToRgb565(f.data, W, H) });
			} catch (e) {
				say(t("editor.boot.bad"), "warn");
			}
		};
		const picker = filePicker(t("editor.boot.pick"), "image/*", custom);
		const cards = [
			card("none", t("editor.boot.logo"), h("span", { class: "boot-thumb boot-logo-thumb" }, t("editor.boot.logo_thumb")), () => put(null)),
			...presets.map((p) => card(p.id, p.name, thumb(p.px, W, H), () => put({ w: W, h: H, px: p.px.slice() }))),
			card("custom", t("editor.boot.custom"), chosen === "custom" ? thumb(img.px, img.w, img.h) : h("span", { class: "boot-thumb boot-logo-thumb" }, "+"),
				() => picker.querySelector("input").click()),
		];
		const big = h("canvas", { width: String(W), height: String(H), class: "boot-preview", "aria-label": t("editor.boot.title") });
		const ctx = big.getContext("2d");
		ctx.fillStyle = "#000";
		ctx.fillRect(0, 0, W, H);
		if (img) ctx.putImageData(rgb565Image(ctx, img.px, img.w, img.h), (W - img.w) >> 1, (H - img.h) >> 1);
		return [h("h3", {}, t("editor.boot.title")), h("p", { class: "small muted" }, t("editor.boot.help", { w: W, h: H })),
			h("div", { class: "boot-cards", role: "group", "aria-label": t("editor.boot.title") }, ...cards),
			h("div", { class: "boot-row" }, big, h("div", { class: "boot-actions" }, picker,
				h("span", { class: "small muted" }, chosen === "none" ? t("editor.boot.none") : chosen === "custom" ? t("editor.boot.custom_now")
					: t("editor.boot.preset_now", { name: presets.find((p) => p.id === chosen)?.name || "" }))))];
	};
	// The background's picture and its solid color (Settings > Display > Background; radios.json background). The mode
	// and the dimming are the radio's own menu rows above
	const bgPart = () => {
		if (!radio?.background) return [];
		const img = g.bgImage;
		const put = (next) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, bgImage: next }));
		const picker = filePicker(t("editor.bg.pick"), "image/*", async (f) => {
			try {
				put({ w: BG_W, h: BG_H, px: await pictureToRgb565(f.data, BG_W, BG_H) });
			} catch (e) {
				say(t("editor.boot.bad"), "warn");
			}
		});
		const big = h("canvas", { width: String(BG_W), height: String(BG_H), class: "boot-preview", "aria-label": t("editor.bg.title") });
		const ctx = big.getContext("2d");
		ctx.fillStyle = "#000";
		ctx.fillRect(0, 0, BG_W, BG_H);
		if (img && img.w === BG_W && img.h === BG_H) {
			ctx.putImageData(rgb565Image(ctx, img.px, BG_W, BG_H), 0, 0);
			// dimmed as the radio does it: 25, 50 (the default) or 75 % toward a dark theme's black
			const dim = (g.menuKeys || {})[BG_DIM_KEY];
			ctx.fillStyle = `rgba(0, 0, 0, ${dim === 1 ? 0.25 : dim === 2 ? 0.75 : 0.5})`;
			ctx.fillRect(0, 0, BG_W, BG_H);
		}
		return [h("h3", {}, t("editor.bg.title")), h("p", { class: "small muted" }, t("editor.bg.help")),
			h("div", { class: "boot-row" }, big, h("div", { class: "boot-actions" }, picker,
				img ? h("button", { type: "button", onclick: () => put(null) }, t("editor.bg.remove")) : null,
				h("span", { class: "small muted" }, img ? t("editor.bg.loaded") : t("editor.bg.none"))))];
	};
	// A font of the user's own (Settings > Display > Font: Custom; radios.json custom_font): a TTF or OTF drawn into the
	// radio's cells, or the designer sheet as a PNG
	const fontPart = () => {
		if (!radio?.custom_font) return [];
		const font = g.customFont;
		const put = (next) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, customFont: next }));
		const picker = filePicker(t("editor.font.pick"), ".ttf,.otf,.png", async (f) => {
			try {
				const next = await readFont(f.data, fontSizes);
				if (next) put(next);
				else say(t("editor.font.empty"), "warn");
			} catch (e) {
				say(t("editor.font.bad", { w: SHEET_W, h: SHEET_H }), "warn");
			}
		});
		const sizes = h("div", { class: "form-row" }, h("span", {}, t("editor.font.sizes")), ...SIZES.map(([w, hh], i) => {
			const box = h("input", { type: "checkbox", id: `font-size-${i}` });
			box.checked = !!(fontSizes & (1 << i));
			box.addEventListener("change", () => (fontSizes = box.checked ? fontSizes | (1 << i) : fontSizes & ~(1 << i)));
			return h("label", { for: `font-size-${i}` }, box, ` ${w}×${hh}`);
		}));
		return [h("h3", {}, t("editor.font.title")), h("p", { class: "small muted" }, t("editor.font.help")), sizes,
			font ? fontPreview(font) : null,
			h("div", { class: "boot-actions" }, picker,
				font ? h("button", { type: "button", onclick: () => put(null) }, t("editor.font.remove")) : null,
				font ? h("button", { type: "button", onclick: () => saveSheet(font) }, t("editor.font.save")) : null,
				h("a", { href: `${ROOT}static/img/font-template.png`, download: "radiovibe-font-template.png" }, t("editor.font.template")),
				h("span", { class: "small muted" }, font ? t("editor.font.loaded", {
					sizes: SIZES.filter((_, i) => font.sizes & (1 << i)).map(([w, hh]) => `${w}×${hh}`).join(", ") }) : t("editor.font.none")))];
	};
	// The solid background's color: any color, stored as the radio's RGB565 (a signed 16-bit value)
	const bgColorRow = (r) => {
		const now = (g.menuKeys || {})[r.key] ?? 0;
		const v = now & 0xFFFF;
		const r8 = (v >> 11) * 255 / 31, g8 = ((v >> 5) & 63) * 255 / 63, b8 = (v & 31) * 255 / 31;
		const hex = (x) => Math.round(x).toString(16).padStart(2, "0");
		const input = h("input", { type: "color", id: "g-bg-color", value: `#${hex(r8)}${hex(g8)}${hex(b8)}` });
		input.addEventListener("change", () => {
			const n = parseInt(input.value.slice(1), 16);
			const c = ((n >> 19) << 11) | (((n >> 10) & 63) << 5) | ((n & 255) >> 3);
			change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general,
				menuKeys: { ...(S.model.general.menuKeys || {}), [r.key]: c > 0x7FFF ? c - 0x10000 : c } }));
		});
		const light = 0.3 * r8 + 0.6 * g8 + 0.1 * b8 > 110;
		return h("div", { class: "form-row" }, h("label", { for: "g-bg-color" }, r.name), input,
			light ? h("span", { class: "small muted" }, t("editor.bg.light")) : null);
	};
	// The fields of their own (kv.js KEYS), by the id of the radio's menu row that sets the same setting
	// (tools/settings_keys.py layout), with what the editor keeps beside a row and the radio has no row for
	const ownRow = {
		key_tones: () => onOff("keyTones", t("editor.pref.keyTones"), null),
		tone_volume: () => choice("toneVolume", t("editor.pref.toneVolume"), range(0, 10)),
		call_end_tone: () => dmrOnly(onOff("callEndTone", t("editor.general.call_end_tone"), t("editor.general.tone_help"))),
		tot_warn_tone: () => onOff("totWarnTone", t("editor.general.tot_warn_tone"), t("editor.general.tone_help")),
		battery_tone: () => onOff("batteryTone", t("editor.general.battery_tone"), t("editor.general.tone_help")),
		tx_deny_tone: () => onOff("txDenyTone", t("editor.general.tx_deny_tone"), t("editor.general.tone_help")),
		brightness: () => choice("brightness", t("editor.pref.brightness"), range(10, 100, 10, " %")),
		backlight_s: () => choice("backlight", t("editor.pref.backlight"), [5, 10, 30, 60, 120, -10, -30, -60, -120, 0].map((v) =>
			[v, v === 0 ? t("editor.pref.never") : v > 0 ? `${dur(v)} / ${dur(4 * v)}` : `${dur(-v)} / ${t("editor.pref.dim")}`])),
		theme: () => themeRow(),
		tot_s: () => choice("tot", t("editor.pref.tot"), [0, 30, 60, 120, 180, 300, 600].map((v) => [v, dur(v)])),
		squelch: () => [choice("squelch", t("editor.pref.squelch"), range(0, 9)),
			// the UHF squelch's correction (a radio with feature UHF_SQL): the codeplug's only, beside Default squelch
			features() !== null && has("UHF_SQL") ? (() => {
				const row = choice("uhfSqlOffset", t("editor.pref.uhfSqlOffset"), range(0, 15).map(([v]) => [v, `+${v}`]));
				row.append(h("span", { class: "small muted" }, t("editor.pref.uhfSqlOffset_help")));
				return row;
			})() : null,
			features() !== null && has("UHF_SQL") ? onOff("uhfSqlRssi", t("editor.pref.uhfSqlRssi"), t("editor.pref.uhfSqlRssi_help")) : null],
		mic_gain: () => choice("micGain", t("editor.pref.micGain"), range(0, 10)),
		gps: () => onOff("gps", t("editor.pref.gps"), null),
		tz: () => choice("timeZone", t("editor.pref.timeZone"), range(-48, 56).map(([q]) => [q, tz(q)])),
		// 0 off, then the receiver asleep x1, x2, x4 between its looks (a stored 1 from the old switch reads Low)
		battery_saver: () => choice("batterySaver", t("editor.pref.batterySaver"), [[0, t("editor.pref.off")], [1, t("editor.pref.saverLow")],
			[2, t("editor.pref.saverMedium")], [3, t("editor.pref.saverHigh")]]),
		auto_off_min: () => choice("autoOff", t("editor.pref.autoOff"), [0, 30, 60, 120].map((v) => [v, v ? `${v} min` : t("editor.pref.off")])),
		low_battery: () => choice("lowBattery", t("editor.pref.lowBattery"), [[0, t("editor.pref.off")], ...range(5, 30, 5, " %")]),
		// the channel knob on Home (a radio with one: its gallery's knobs)
		knob_home: () => (radio?.home_keys?.length ? choice("knobHome", t("editor.keys.knob"),
			[0, 1, 2].map((v) => [v, t(`editor.keys.knob.${v}`)])) : null),
		auto_lock_s: () => choice("autoLock", t("editor.pref.autoLock"), [0, 30, 60, 300].map((v) => [v, dur(v)])),
	};
	// after a menu row: the Ultra level's place (a radio with feature POWER_ULTRA), beside Default power
	const afterRow = {
		master_power: () => (features() !== null && has("POWER_ULTRA") ? (() => {
			const row = choice("ultraPct", t("editor.pref.ultraPct"), range(0, 100, 10, " %"));
			row.append(h("span", { class: "small muted" }, t("editor.pref.ultraPct_help")));
			return row;
		})() : null),
	};
	// a signaling tone record of the settings area (kv.js RECORD_KEYS, codeplug-settings.md 3.3): Default, or Set with the
	// outputs and the ten steps. A value out of range is the Problems tab's to say
	const sigBlock = (row) => {
		const rec = g[row.name];
		const id = `g-${row.name}`;
		const put = (next) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, [row.name]: next }));
		const title = h("h4", { class: "sig-title" }, t(`editor.sig.${row.name.slice(3).toLowerCase()}`));
		if (rec == null) {
			return h("section", { class: "sig-card sig-off" }, h("div", { class: "sig-head" }, title,
				h("span", { class: "small muted sig-state" }, t("editor.sig.unset")),
				button(t("editor.sig.customize"), () => put({ dmr: 0, fm: 0, hz: Array(SIG_STEPS).fill(0), ms: Array(SIG_STEPS).fill(0) }), { quiet: true })));
		}
		const outputs = (key, air) => {
			if (key === "dmr" && noDmr) return null;	// a radio without DMR: its output stays as it is
			const o = h("select", { id: `${id}-${key}` },
				...[0, 1, 2, 3, 4].filter((v) => air || (v !== 3 && v !== 4)).map((v) => h("option", { value: String(v) }, t(`editor.sig.out.${v}`))));
			o.value = String(rec[key]);
			o.addEventListener("change", () => put({ ...rec, [key]: Number(o.value) }));
			return h("div", { class: "form-row" }, h("label", { for: o.id }, t(`editor.sig.${key}`)), o);
		};
		// a step's cell: a number that stays as typed until it is valid; an out of range one is marked, never clamped
		const cell = (key, i, max, step) => {
			const bad = rec[key][i] > max || rec[key][i] % step !== 0;
			const inp = h("input", { type: "number", min: "0", max: String(max), step: String(step), value: String(rec[key][i]), inputmode: "numeric",
				class: bad ? "sig-bad" : "", "aria-invalid": bad ? "true" : "false",
				"aria-label": `${t("editor.sig.step", { n: i + 1 })} ${t(`editor.sig.${key === "hz" ? "hz" : "ms"}`)}` });
			inp.addEventListener("change", () => {
				const n = Math.trunc(Number(inp.value));
				put({ ...rec, [key]: rec[key].map((x, j) => (j === i ? (Number.isFinite(n) && n >= 0 ? n : 0) : x)) });
			});
			return h("td", {}, inp);
		};
		// the chain ends at the first step of 0 ms (kv.js, sigtone.h), so the steps after it are shown dimmed
		let ended = false;
		const rows = Array.from({ length: SIG_STEPS }, (_, i) => {
			const dim = ended;
			if (rec.ms[i] === 0) ended = true;
			return h("tr", { class: dim ? "sig-dim" : "" }, h("th", { scope: "row" }, String(i + 1)),
				cell("hz", i, SIG_HZ_MAX, SIG_HZ_UNIT), cell("ms", i, SIG_MS_MAX, 10));
		});
		let total = 0;
		for (const m of rec.ms) {
			if (m === 0) break;
			total += m;
		}
		const sum = h("p", { class: "small sig-total" + (total > SIG_MS_MAX ? " ed-err" : " muted") },
			total === 0 ? t("editor.sig.empty") : t(total > SIG_MS_MAX ? "editor.sig.over" : "editor.sig.total", { ms: total, max: SIG_MS_MAX }));
		const roll = h("div", { class: "sig-roll", role: "img", "aria-label": t("editor.sig.roll", { ms: total }) });
		roll.innerHTML = sigRollSvg(rec);
		const play = button(t("editor.sig.play"), () => sigPlay(rec, play, t), { quiet: true });
		return h("section", { class: "sig-card" },
			h("div", { class: "sig-head" }, title, play, button(t("editor.sig.reset"), () => put(null), { quiet: true })),
			h("div", { class: "sig-body" },
				h("div", { class: "sig-side" }, h("div", { class: "sig-outs" }, outputs("dmr", row.air), outputs("fm", row.fmAir)), roll, sum),
				h("div", { class: "sig-tables" }, ...[rows.slice(0, SIG_STEPS / 2), rows.slice(SIG_STEPS / 2)].map((half) =>
					h("table", { class: "sig-steps" },
						h("thead", {}, h("tr", {}, h("th", {}, t("editor.sig.step_col")), h("th", {}, t("editor.sig.hz")), h("th", {}, t("editor.sig.ms")))),
						h("tbody", {}, ...half))))));
	};
	// The radio's other Settings rows (menusettings.js, kv.js menu keys), grouped as its menus are: each Default (the
	// radio keeps its own) or a value. The list comes from the radio, so a row its menus gain or lose follows
	const menuRows = () => {
		// the radio also lists the rows with fields of their own above (keys below 0x0040): only the others here
		// a setting the radio shows in two menus (Settings > Power saving gathers some): once, in its own menu
		const all = settingsRows(S.conn?.settings, radio?.settings).filter((r) => isMenuKey(r.key));
		const home = new Map();
		for (const r of all) if (!home.has(r.key) || home.get(r.key).group === "Power saving") home.set(r.key, r);
		const rows = all.filter((r) => home.get(r.key) === r);
		const mk = g.menuKeys || {};
		const put = (key, v) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general,
			menuKeys: { ...(S.model.general.menuKeys || {}), [key]: v } }));
		// the radio's own value: the build's list has it (tools/settings_keys.py DEFAULTS)
		const defOf = (r) => r.default ?? (radio?.settings || []).find((b) => b.key === r.key)?.default ?? null;
		const row = (r) => {
			const id = `mk-${r.key}`;
			const now = mk[r.key] ?? null;
			// a number the build names (the power levels): the build's names for its values
			const named = (radio?.settings || []).find((b) => b.key === r.key && b.type === "list");
			if (r.type === "number" && named && named.choices.length === r.max - r.min + 1) r = { ...r, type: "list", choices: named.choices };
			// a number kept in fixed point (the fixed position, 1e-7 degree): the build says its scale and unit
			const built = (radio?.settings || []).find((b) => b.key === r.key);
			const scale = r.scale ?? built?.scale ?? 0;
			if (scale && !r.unit && built?.unit) r = { ...r, unit: built.unit };
			const div = 10 ** scale;
			const shown = (v) => (scale ? (v / div).toFixed(scale) : String(v));
			let opts = r.type === "toggle" ? [[1, t("editor.general.on")], [0, t("editor.general.off")]]
				: r.type === "list" ? r.choices
				: !scale && (r.max - r.min) / r.step <= 80 ? range(r.min, r.max, r.step, r.unit ? ` ${r.unit.trim()}` : "") : null;
			let input;
			if (opts) {
				input = defSelect(id, opts, now, defOf(r), (v) => put(r.key, v), S.conn?.settings ? r.value ?? null : null);
			} else {
				const d = defOf(r);
				input = h("input", { type: "number", id, min: shown(r.min), max: shown(r.max), step: scale ? String(1 / div) : String(r.step),
					value: now == null ? "" : shown(now),
					placeholder: d == null ? t("editor.general.not_set") : t("editor.general.is_default", { value: shown(d) }) });
				input.addEventListener("change", () => {
					const v = input.value.trim() === "" ? null : Math.round(Number(input.value) * div);
					if (v !== null && !(Number.isInteger(v) && v >= r.min && v <= r.max)) {
						input.value = now == null ? "" : shown(now);
						return say(t("editor.err.range", { min: shown(r.min), max: shown(r.max) }), "warn");
					}
					put(r.key, v);
				});
			}
			const onRadio = S.conn?.settings && r.value != null ? (opts?.find(([v]) => v === r.value)?.[1] ?? `${shown(r.value)}${r.unit ? ` ${r.unit.trim()}` : ""}`) : null;
			// the radio's own value: the build's list has it (tools/settings_keys.py DEFAULTS)
			const def = r.default ?? (radio?.settings || []).find((b) => b.key === r.key)?.default;
			const unit = r.unit ? ` ${r.unit.trim()}` : "";
			const defText = def == null ? null : t("editor.general.default_is",
				{ value: opts?.find(([v]) => v === def)?.[1] ?? `${shown(def)}${unit}` });
			const note = [defText, onRadio != null ? t("editor.menu.on_radio", { value: onRadio }) : null].filter(Boolean).join(" ");
			return h("div", { class: "form-row" }, h("label", { for: id }, r.name), input,
				note ? h("span", { class: "small muted" }, note) : null);
		};
		// Talk permit tone: the radio's Settings > Sound row, its presets of the FM start tone on the speaker (ui_menus.c
		// tpt_*), kept in the start tone's record (sigBegin); before TPT volume, as on the radio
		const tptVolKey = (radio?.settings || []).find((b) => b.id === "tpt_volume")?.key;
		const TPT = { none: [[], []], single: [[750], [60]], triple: [[900, 0, 900, 0, 900], [20, 20, 30, 20, 50]] };
		const tptRec = (p) => ({ dmr: g.sigBegin?.dmr ?? 0, fm: p === "none" ? 0 : 2,
			hz: Array.from({ length: SIG_STEPS }, (_, i) => TPT[p][0][i] ?? 0), ms: Array.from({ length: SIG_STEPS }, (_, i) => TPT[p][1][i] ?? 0) });
		const tptNow = () => {
			const rec = g.sigBegin;
			if (rec == null) return "";
			return Object.keys(TPT).find((p) => { const x = tptRec(p); return x.fm === rec.fm && x.hz.every((v, i) => v === rec.hz[i]) && x.ms.every((v, i) => v === rec.ms[i]); }) || "custom";
		};
		const tptRow = () => {
			const now = tptNow();
			// None is the factory choice: marked (Default)
			const sel = h("select", { id: "g-tpt" },
				...["none", "single", "triple"].map((p) => h("option", { value: p }, p === "none" ? t("editor.general.is_default", { value: t(`editor.tpt.${p}`) }) : t(`editor.tpt.${p}`))),
				now === "custom" ? h("option", { value: "custom", disabled: "" }, t("editor.tpt.custom")) : null);
			sel.value = now || "none";
			sel.addEventListener("change", () => change(t("editor.undo.edit"),
				() => (S.model.general = { ...S.model.general, sigBegin: tptRec(sel.value) })));	// None too: written, as defSelect
			return h("div", { class: "form-row" }, h("label", { for: "g-tpt" }, t("editor.tpt.label")), sel,
				h("span", { class: "small muted" }, `${t("editor.general.default_is", { value: t("editor.tpt.none") })} ${t("editor.tpt.help")}`));
		};
		// each row's element by its key, Talk permit tone before TPT volume as on the radio
		return { rows, el: (r) => (tptVolKey != null && r.key === tptVolKey ? [tptRow(), row(r)] : [row(r)]) };
	};
	// The settings laid out as the radio's menus are (radios.json settings_layout: its groups and rows in order), each
	// group on the tab of its kind: Display on Themes, Keys and Key lock on Keys, Tools > APRS on APRS, the rest here.
	// A row the connected radio lists that the layout doesn't name goes last in its group
	const menu = menuRows();
	const build = radio?.settings || [];
	const keyOf = (id) => build.find((b) => b.id === id)?.key;
	const groups = (radio?.settings_layout || []).map(([name, ids]) => ({ name, ids: [...ids] }));
	for (const r of menu.rows) {
		if (groups.some((gr) => gr.ids.some((id) => keyOf(id) === r.key))) continue;
		let gr = groups.find((x) => x.name === r.group);
		if (!gr) groups.push((gr = { name: r.group, ids: [] }));
		gr.ids.push(r.key);
	}
	// "Location > Fixed position": right after Location, titled Fixed position
	for (const gr of [...groups]) {
		const k = gr.name.indexOf(" > ");
		const parent = k > 0 ? groups.find((x) => x.name === gr.name.slice(0, k)) : null;
		if (!parent) continue;
		groups.splice(groups.indexOf(gr), 1);
		groups.splice(groups.indexOf(parent) + 1, 0, { ...gr, title: gr.name.slice(k + 3), sub: true });
	}
	const TAB_OF = { "Display": "themes", "Keys": "keys", "Key lock": "keys", "Tools > APRS": "aprs" };
	const rowsOf = (gr) => gr.ids.flatMap((id) => {
		const own = typeof id === "string" ? ownRow[id] : null;
		const key = typeof id === "string" ? keyOf(id) : id;
		const r = key != null ? menu.rows.find((x) => x.key === key) : null;
		return [own ? own() : r ? (r.key === BG_COLOR_KEY ? bgColorRow(r) : menu.el(r)) : null, typeof id === "string" && afterRow[id] ? afterRow[id]() : null].flat();
	}).filter(Boolean);
	const groupPart = (gr, extra = []) => {
		const rows = [...rowsOf(gr), ...extra].filter(Boolean);
		return rows.length ? [gr.title === "" ? null : h("h4", { class: "pref-title" + (gr.sub ? " pref-sub" : "") }, gr.title || gr.name),
			h("div", { class: "form-grid ed-radio-form" }, ...rows)] : [];
	};
	const sigPart = () => [h("h4", { class: "pref-title" }, t("editor.sig.title")),
		h("p", { class: "small muted" }, t("editor.sig.help")), h("div", { class: "sig-grid" }, ...RECORD_KEYS.map(sigBlock))];
	const tabGroups = (tab) => groups.filter((gr) => (TAB_OF[gr.name] || "radio") === tab);
	if (section === "themes") {
		return h("div", {},
			h("h3", {}, t("editor.themes.title")), h("p", { class: "small muted" }, t("editor.themes.help")),
			...tabGroups("themes").flatMap((gr) => groupPart(gr)),
			...customThemePart(g, radio),
			h("h3", {}, t("editor.themes.boot_text")),
			h("div", { class: "form-grid ed-radio-form" },
				field("bootLine1", t("editor.general.boot1"), LIMITS.bootText, null, text(LIMITS.bootText)),
				field("bootLine2", t("editor.general.boot2"), LIMITS.bootText, null, text(LIMITS.bootText))),
			...bgPart(), ...fontPart(), ...bootPart());
	}
	if (section === "keys") {
		return h("div", {}, ...keysPart(), ...quickPart(), ...tabGroups("keys").flatMap((gr) => groupPart(gr)));
	}
	if (section === "aprs") {
		// the radio's Tools > APRS settings, then Monitor Mode and its mute list, above the APRS list
		if (!has("APRS_RX") && !tabGroups("aprs").length) return null;
		const monitor = has("APRS_RX") ? [onOff("aprsHeardAlert", t("editor.pref.aprsHeardAlert"), t("editor.pref.aprsHeardAlert_help")),
			field("aprsMute", t("editor.pref.aprsMute"), 200, t("editor.pref.aprsMute_help"), (v) => muteListValid(v) ?
				{ value: muteCalls(v).join(", ") } : { error: t("editor.pref.aprsMute_bad", { max: MUTE_MAX }) })] : [];
		const aprsGroups = tabGroups("aprs");
		// the message composer's quick replies (records.js QUICK_KEY), offered in this order when replying
		const quick = [h("h4", { class: "pref-title" }, t("editor.pref.quickReplies")),
			h("p", { class: "small muted" }, t("editor.pref.quickReplies_help")),
			h("div", { class: "form-grid ed-radio-form" }, ...QUICK_NAMES.map((n, i) => field(n, t("editor.pref.quickReply", { n: i + 1 }),
				QUICK_LEN, null, (v) => quickReplyValid(v.trim()) ? { value: v.trim() } :
					{ error: t("editor.pref.quickReply_bad", { max: QUICK_LEN }) })))];
		// APRS contacts (records.js CONTACTS_KEY): the radio's Contacts and the composer's To row offer them in this order.
		// A row with a callsign is a contact; every row is read again on each change
		const rows = Array.from({ length: CONTACTS_MAX }, (_, i) => {
			const c = (g.aprsContacts || [])[i] || { call: "", name: "" };
			return {
				call: h("input", { type: "text", value: c.call, maxlength: CONTACT_CALL - 1, spellcheck: "false", id: `ac-call-${i}`,
					placeholder: t("editor.pref.contactCall"), "aria-label": t("editor.pref.contactCall") + " " + (i + 1) }),
				name: h("input", { type: "text", value: c.name, maxlength: CONTACT_NAME, spellcheck: "false", id: `ac-name-${i}`,
					placeholder: t("editor.pref.contactName"), "aria-label": t("editor.pref.contactName") + " " + (i + 1) }),
			};
		});
		const contactErr = h("span", { class: "small ed-err" });
		const readContacts = () => {
			const list = [];
			for (const r of rows) {
				const call = r.call.value.trim().toUpperCase(), name = r.name.value.trim();
				r.call.value = call;
				if (!call && !name) continue;
				if (!contactCallValid(call) || !contactNameValid(name)) {
					contactErr.textContent = t("editor.pref.contact_bad", { max: CONTACT_NAME });
					return;
				}
				list.push({ call, name });
			}
			contactErr.textContent = "";
			change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, aprsContacts: list }));
		};
		// after the focus moved on (Tab to the name), so the tab made again gives the next box its focus back
		const later = () => setTimeout(readContacts, 0);
		for (const r of rows) {
			r.call.addEventListener("change", later);
			r.name.addEventListener("change", later);
		}
		const contacts = [h("h4", { class: "pref-title" }, t("editor.pref.contacts")),
			h("p", { class: "small muted" }, t("editor.pref.contacts_help", { max: CONTACTS_MAX })),
			h("div", { class: "ed-contacts", style: "display: grid; grid-template-columns: auto 8em 1fr; gap: 0.3em 0.6em; align-items: center; max-width: 32em" },
				...rows.flatMap((r, i) => [h("span", { class: "small muted" }, String(i + 1)), r.call, r.name])),
			contactErr];
		return h("details", { class: "ed-aprs-settings", open: "", style: "margin-bottom: 1em" }, h("summary", {}, t("editor.aprs.settings")),
			...(aprsGroups.length ? aprsGroups.flatMap((gr, i) => groupPart({ ...gr, title: "" },
				i === aprsGroups.length - 1 ? monitor : [])) : groupPart({ name: "", ids: [], title: "" }, monitor)),
			...quick, ...contacts);
	}
	// FM Radio's presets (records.js FMP_KEY): Tools > FM Radio steps through them in this order. A row with a frequency
	// is a preset; every row is read again on each change, after the focus moved on
	function fmPresetsPart() {
		if (!has("BCAST_FM")) return [];
		const rows = Array.from({ length: FMP_MAX }, (_, i) => {
			const p = (g.fmPresets || [])[i] || { mhz: "", name: "" };
			return {
				mhz: h("input", { type: "text", value: p.mhz, maxlength: 6, inputmode: "decimal", spellcheck: "false", id: `fmp-mhz-${i}`,
					placeholder: t("editor.fmp.mhz"), "aria-label": t("editor.fmp.mhz") + " " + (i + 1) }),
				name: h("input", { type: "text", value: p.name, maxlength: FMP_NAME, spellcheck: "false", id: `fmp-name-${i}`,
					placeholder: t("editor.fmp.name"), "aria-label": t("editor.fmp.name") + " " + (i + 1) }),
			};
		});
		const err = h("span", { class: "small ed-err" });
		const read = () => {
			const list = [];
			for (const r of rows) {
				const mhz = r.mhz.value.trim().replace(",", "."), name = r.name.value.trim();
				if (!mhz && !name) continue;
				if (!fmpMhzValid(mhz) || !fmpNameValid(name)) {
					err.textContent = t("editor.fmp.bad", { max: FMP_NAME });
					return;
				}
				list.push({ mhz: String(Number(mhz)), name });
			}
			err.textContent = "";
			change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, fmPresets: list }));
		};
		const later = () => setTimeout(read, 0);
		for (const r of rows) {
			r.mhz.addEventListener("change", later);
			r.name.addEventListener("change", later);
		}
		return [h("h3", {}, t("editor.fmp.title")), h("p", { class: "small muted" }, t("editor.fmp.help", { max: FMP_MAX })),
			h("div", { class: "ed-contacts", style: "display: grid; grid-template-columns: auto 6em 1fr; gap: 0.3em 0.6em; align-items: center; max-width: 28em" },
				...rows.flatMap((r, i) => [h("span", { class: "small muted" }, String(i + 1)), r.mhz, r.name])),
			err];
	}
	const radioGroups = tabGroups("radio");
	const parts = [
		h("div", { class: "form-grid ed-radio-form" },
			dmrOnly(field("dmrId", t("editor.general.dmr_id"), 8, t("editor.general.dmr_id_help"), num(0, 0xFFFFFF))),
			field("radioName", t("editor.general.radio_name"), LIMITS.radioName, noDmr ? null : t("editor.general.radio_name_help"), text(LIMITS.radioName)),
			dmrOnly(field("groupHang", t("editor.general.group_hang"), 3, t("editor.general.hang_help"), num(0, 255))),
			dmrOnly(field("privateHang", t("editor.general.private_hang"), 3, t("editor.general.hang_help"), num(0, 255))),
			dmrOnly(field("arsServer", t("editor.general.ars_server"), 8, t("editor.general.ars_server_help"), areaKey("arsServer"))),
			dmrOnly(field("ipGateway", t("editor.general.ip_gateway"), 8, t("editor.general.ip_gateway_help"), areaKey("ipGateway"))),
			...modeSettingsPart(api(), features())),
		h("h3", {}, t("editor.pref.title")),
		h("p", { class: "small muted" }, t(S.conn?.settings ? "editor.menu.help_radio" : "editor.pref.help")),
		// the groups in the radio's order, Signaling tones where the radio has it (else last)
		...radioGroups.flatMap((gr) => (gr.name === "Signaling tones" ? [...groupPart(gr), ...sigPart()] : groupPart(gr))),
		...(radioGroups.some((gr) => gr.name === "Signaling tones") ? [] : sigPart()),
		...fmPresetsPart(),
	];
	if (S.conn) {
		const p = S.conn.probe;
		parts.push(h("h3", {}, t("editor.connected_radio")), h("dl", { class: "specs" },
			h("dt", {}, t("editor.radio_model")), h("dd", {}, S.conn.radio.name),
			h("dt", {}, t("editor.firmware")), h("dd", {}, p?.git || "?")));
	}
	return h("div", {}, ...parts);
}

// --- The Custom theme (themes.js): the radio's theme 9, its colors kept in the codeplug ---

function customThemePart(g, radio) {
	const [W, H] = String(radio?.gallery || "160x128").split("x").map(Number);
	const th = g.customTheme;
	const put = (next) => change(t("editor.undo.edit"), () => (S.model.general = { ...S.model.general, customTheme: next }));
	const head = [h("h3", {}, t("editor.themes.custom")), h("p", { class: "small muted" }, t("editor.themes.custom_help"))];
	const start = h("select", { id: "ct-start", "aria-label": t("editor.themes.start") },
		...PRESET_ORDER.map((k) => h("option", { value: k }, t(`editor.themes.preset.${k}`))));
	start.value = "obsidian";
	const fromPreset = button(th ? t("editor.themes.restart") : t("editor.themes.create"), () => {
		if (th && !window.confirm(t("editor.themes.restart_confirm"))) return;
		put(themeFrom(start.value, th?.name || ""));
	});
	const importer = filePicker(t("editor.themes.import"), ".json,application/json", (f) => {
		try {
			put(themeFromJson(new TextDecoder().decode(f.data)));
			say(t("editor.themes.imported"), "info");
		} catch {
			say(t("editor.themes.bad_file"), "warn");
		}
	});
	const startRow = h("div", { class: "form-row ct-start" }, h("label", { for: "ct-start" }, t("editor.themes.start")), start, fromPreset, importer);
	if (!th) return [...head, startRow];
	const set = (patch) => put({ ...th, ...patch, colors: { ...th.colors, ...(patch.colors || {}) } });
	const canvas = h("canvas", { width: String(W), height: String(H), class: "boot-preview ct-preview", "aria-label": t("editor.themes.preview") });
	drawPreview(canvas, th);
	const name = h("input", { type: "text", id: "ct-name", value: th.name || "", maxlength: "40", spellcheck: "false" });
	name.addEventListener("change", () => set({ name: name.value.trim() }));
	const style = h("select", { id: "ct-style" }, ...STYLES.map((s) => h("option", { value: s }, t(`editor.themes.style.${s}`))));
	style.value = th.style;
	style.addEventListener("change", () => set({ style: style.value }));
	const light = h("input", { type: "checkbox", id: "ct-light" });
	light.checked = th.light;
	light.addEventListener("change", () => set({ light: light.checked }));
	const swatch = (f) => {
		const inp = h("input", { type: "color", id: `ct-${f.id}`, value: from565(to565(th.colors[f.id])) });
		// live preview while the picker moves; one undo step when it is let go
		inp.addEventListener("input", () => drawPreview(canvas, { ...th, colors: { ...th.colors, [f.id]: inp.value } }));
		inp.addEventListener("change", () => set({ colors: { [f.id]: inp.value } }));
		return h("div", { class: "form-row ct-color" }, h("label", { for: inp.id }, t(`editor.themes.color.${f.id}`)), inp);
	};
	const exportBtn = button(t("editor.themes.export"), () => {
		const file = (th.name || "radiovibe-theme").replace(/[^\w -]+/g, "").trim().replace(/\s+/g, "-") || "radiovibe-theme";
		download(`${file}.json`, new TextEncoder().encode(themeToJson(th)), "application/json");
	});
	const remove = button(t("editor.themes.remove"), () => window.confirm(t("editor.themes.remove_confirm")) && put(null), { quiet: true });
	return [...head,
		h("div", { class: "boot-row ct-row" }, canvas, h("div", { class: "boot-actions" },
			h("div", { class: "form-grid ed-radio-form" },
				h("div", { class: "form-row" }, h("label", { for: "ct-name" }, t("editor.themes.name")), name),
				h("div", { class: "form-row" }, h("label", { for: "ct-style" }, t("editor.themes.style")), style),
				h("div", { class: "form-row" }, h("label", { for: "ct-light" }, t("editor.themes.light")), light)),
			h("p", {}, exportBtn, " ", remove),
			h("p", { class: "small muted" }, g.theme === 9 ? t("editor.themes.in_use") : t("editor.themes.not_in_use")))),
		startRow,
		...GROUPS.map((grp) => [h("h4", { class: "pref-title" }, t(`editor.themes.group.${grp}`)),
			h("div", { class: "form-grid ed-radio-form ct-colors" }, ...FIELDS.filter((f) => f.group === grp).map(swatch))]).flat()];
}

// --- Signaling tone roll and preview ---

// The chain as a pitch against time: a bar a step, as wide as it lasts on a fixed axis of SIG_MS_MAX and as high as its
// frequency (0 to SIG_HZ_MAX). A pause is a tick on the baseline. Steps after the first of 0 ms are not drawn; what is
// past the limit is marked. Numbers only, so it is safe to set as markup
function sigRollSvg(rec) {
	const W = 900, H = 72, pad = 2;
	let x = 0, out = "";
	for (let i = 0; i < SIG_STEPS && rec.ms[i] > 0; i++) {
		const w = rec.ms[i], hz = Math.min(rec.hz[i], SIG_HZ_MAX);
		const over = x + w > SIG_MS_MAX;
		const cls = over ? "sig-r-over" : "sig-r-bar";
		if (hz === 0) out += `<rect class="sig-r-pause" x="${x}" y="${H - 3}" width="${Math.max(w - 2, 1)}" height="3"/>`;
		else {
			const bh = Math.max(4, Math.round((hz / SIG_HZ_MAX) * (H - pad * 2)));
			out += `<rect class="${cls}" x="${x}" y="${H - bh}" width="${Math.max(w - 2, 1)}" height="${bh}" rx="2"/>`;
		}
		x += w;
	}
	const grid = [300, 600].map((g) => `<line class="sig-r-grid" x1="${g}" x2="${g}" y1="0" y2="${H}"/>`).join("");
	return `<svg viewBox="0 0 ${W} ${H}" preserveAspectRatio="none" focusable="false"><rect class="sig-r-bg" width="${W}" height="${H}" rx="4"/>${grid}${out}</svg>`;
}

let sigAudio = null;
// Plays the chain on the browser's speaker: a sine a step with 2 ms fades, as the radio makes it (sigtone.c)
function sigPlay(rec, btn, t) {
	try {
		sigAudio = sigAudio || new (window.AudioContext || window.webkitAudioContext)();
		const ctx = sigAudio;
		const now = ctx.currentTime + 0.05;
		let at = now;
		for (let i = 0; i < SIG_STEPS && rec.ms[i] > 0; i++) {
			const d = Math.min(rec.ms[i], SIG_MS_MAX) / 1000;
			if (rec.hz[i] > 0) {
				const o = ctx.createOscillator(), g = ctx.createGain();
				o.frequency.value = Math.min(rec.hz[i], SIG_HZ_MAX);
				g.gain.setValueAtTime(0, at);
				g.gain.linearRampToValueAtTime(0.25, at + 0.002);
				g.gain.setValueAtTime(0.25, Math.max(at + 0.002, at + d - 0.002));
				g.gain.linearRampToValueAtTime(0, at + d);
				o.connect(g).connect(ctx.destination);
				o.start(at);
				o.stop(at + d + 0.01);
			}
			at += d;
		}
		btn.disabled = true;
		setTimeout(() => { btn.disabled = false; }, Math.max(100, (at - now) * 1000 + 100));
	} catch {
		btn.textContent = t("editor.sig.no_audio");
	}
}

// --- Problems tab ---

// A radio setting's problem: the tab that holds its row (Radio, Themes, Keys or APRS), scrolled to it and focused
function showSetting(field) {
	for (const tab of ["radio", "themes", "keys", "aprs"]) {
		show(tab);
		const el = field ? document.getElementById(`g-${field}`) : null;
		if (el) {
			el.scrollIntoView({ block: "center" });
			el.focus();
			return;
		}
	}
	show("radio");
}

// A problem's field in words: a table's column name, else a Radio tab setting's label, else its own name
const fieldLabel = (f) => {
	for (const k of [`editor.field.${f}`, `editor.pref.${f}`, `editor.general.${f}`]) if (t(k) !== k) return t(k);
	return f;
};

function problemsTab(p) {
	if (!p.length) return notice(t("editor.problems.none"), "ok");
	const rows = p.map((x) => {
		const what = x.item ? (x.item.number ? `${t(`editor.tab.${x.table}`)} ${x.item.number} · ${x.item.name}` : `${t(`editor.tab.${x.table}`)} · ${x.item.name}`) : t(`editor.tab.${x.table === "general" ? "radio" : x.table}`);
		const go = x.item ? button(t("editor.problems.show"), () => {
			show(x.table);
			S.grid?.g.focusRow(x.item);
		}, { quiet: true }) : button(t("editor.problems.show"), () => (x.table === "general" ? showSetting(x.field) : show(x.table)), { quiet: true });
		return h("tr", {}, h("td", {}, h("span", { class: `badge ${x.level === "error" ? "badge-bad" : "badge-testing"}` }, t(`editor.level.${x.level}`))),
			h("td", {}, what), h("td", {}, t(`editor.problem.${x.code}`, { ...x.params, field: x.field ? fieldLabel(x.field) : "" })), h("td", {}, go));
	});
	return h("div", { class: "table-wrap" }, h("table", { class: "data" }, h("tbody", {}, ...rows)));
}

// --- Files ---

// A codeplug read from a file in place of the one open, after a question when that has unsaved changes: load() drops
// its undo and its draft. adopt: another firmware's, its powers taken to this radio's levels (powers.js)
function replaceWith(image, name, then, { adopt = false } = {}) {
	const model = decode(image);
	if (adopt) adoptPowers(model.channels, features());
	const go = () => {
		load(model, name.replace(/\.[^.]+$/, ""));
		then();
	};
	if (S.dirty) confirmDialog(t("editor.open_confirm", { name }), t("editor.open"), go);
	else go();
}

async function openPicked(name, bytes) {
	try {
		const f = await openFile(name, bytes);
		if (f.kind === "image") {
			replaceWith(f.image, name, () => say(t("editor.opened", { name }), "ok"));
		} else if (f.kind === "converted") {
			// another firmware's codeplug (a stock radio's backup, say): converted, never shown as raw bytes
			replaceWith(f.image, name, () => {
				const c = f.counts;
				diag.note("codeplug converted", { from: f.from, ...c, notes: f.notes });
				say(t("editor.converted", { name, format: t(`editor.format.${f.from}`), channels: c.channels, zones: c.zones, contacts: c.contacts, rxLists: c.rxLists }),
					f.notes.length ? "warn" : "ok");
				if (f.notes.length) {
					dialog(t("editor.converted_left_out"), [h("ul", {}, ...f.notes.map((x) => h("li", {}, t(`editor.qdmr.note.${x.code}`, { n: x.n }))))],
						null, null, () => {}, { cancel: t("editor.close") });
				}
			}, { adopt: true });
		} else if (f.kind === "foreign") {
			diag.note("codeplug not readable", { format: f.format, size: bytes.length });
			say(f.format === "tyt-uv380-rdt" ? t("editor.err.foreign_rdt") : t("editor.err.foreign", { format: t(`editor.format.${f.format}`) }), "bad");
		} else {
			const handled = await extensions.openText(f, name, api());
			if (!handled) say(t("editor.err.unknown_file", { name }), "bad");
		}
	} catch (e) {
		const rec = diag.error("open file", e, { name, size: bytes?.length });
		say(e instanceof FileError ? t(`editor.err.${e.code}`, { name }) : t("editor.err.open_failed", { error: e.message }), "bad", { report: rec });
	}
}

function saveFile(kind) {
	const errors = problems().filter((p) => p.level === "error");
	if (errors.length) return say(t("editor.err.fix_first", { n: errors.length }), "bad");
	const img = encode(S.model);
	// keys (channel-modes.md 8) go into a file only when the user turns them on for this export
	const n = countSecrets(img.bytes);
	if (!n) return saveImage(kind, img);
	const box = h("input", { type: "checkbox", id: "keep-secrets" });
	dialog(t("editor.secrets.title"), [h("p", {}, t("editor.secrets.text", { n })),
		h("div", { class: "form-row form-check" }, h("label", { for: "keep-secrets" }, t("editor.secrets.include")), box)],
	t("editor.save"), (close) => {
		close();
		if (!box.checked) withoutSecrets(img.bytes);
		saveImage(kind, img);
	});
}

function saveImage(kind, img) {
	if (kind === "tftp") {
		download("codeplug.bin", tftpBytes(img, iddbEnd(S.conn?.radio)));
		say(t("editor.saved_tftp"), "info");
		return;
	}
	download(`${datedName(S.fileName)}.bin`, saveBytes(img));
	S.dirty = false;
	refresh();
	draftSoon();
}

function newCodeplug() {
	const go = () => {
		load(empty(), "codeplug");
		clearDraft();
	};
	if (S.dirty) confirmDialog(t("editor.new_confirm"), t("editor.new"), go);
	else go();
}

// --- Radio ---

// again: what the user asked for, done once more by the link that lists every port
async function connect(again) {
	// a connection whose port went away (a radio unplugged, or restarted after a write) is made again: kept, every
	// later read or write went to nothing and failed with no answer
	if (S.conn?.transport.lost) {
		diag.note("radio connection lost: connecting again");
		await dropConnection();
	}
	if (S.conn) return S.conn;
	let stream, cable = false;
	if (S.sim) {
		// #sim-compact: firmware that reads a format C ID database; &release=vYY.M: a radio that runs that release;
		// &git_time=N: a build of a commit from that time (Unix seconds)
		const hash = location.hash;
		// &board=NAME&features=A,B: another radio, by its debug link name, running those features (#sim&board=HA2&features=FM)
		const param = (k) => hash.match(new RegExp(`[#&]${k}=([\\w.,-]+)`))?.[1];
		S.fake = S.fake || new FakeCpsRadio({ board: param("board") || "DM-1701", image: CodeplugImage.blank().bytes, foreign: hash === "#sim-foreign",
			// #sim-modes: firmware that runs every channel mode the editor knows (modes.js)
			features: param("features") || (hash.startsWith("#sim-compact") ? "FM,DMR,IDDB_COMPACT" : hash.startsWith("#sim-modes") ? "FM,DMR,DMR_TRUNK,P25,P25_TRUNK,NXDN" : "FM,DMR"), release: hash.match(/[#&]release=([\w.]+)/)?.[1],
			gitTime: Number(hash.match(/[#&]git_time=(\d+)/)?.[1]) || 0 });
		stream = S.fake.stream();
	} else {
		if (!serialSupported()) throw new TransportError("no_serial");
		// one chooser for both links: the radio's own USB port, or a programming cable, told apart by the port's USB ID.
		// A port granted before where RadioFoundry answers needs no chooser. A radio in USB network mode is asked for
		// its serial port first, where WebUSB reaches it (netmode.js); it goes back when it restarts. The wait is short:
		// the chooser below must still open in this click
		await toSerial({ http: false, ms: CLICK_WAIT_MS });
		const known = await knownRadioPort([RFOUNDRY_USB, ...CABLES]);
		let port = known?.port;
		if (!port) {
			try {
				port = await serialApi().requestPort(S.everyPort ? {} : { filters: [RFOUNDRY_USB, ...CABLES] });
			} catch (e) {
				if (e?.name !== "NotFoundError") throw e;
				say(t("editor.connect.none"), "warn");
				// the message says a radio in network mode isn't listed: the radio's own page switches it where
				// WebUSB couldn't (netmode.js). A tab, so from a click
				const go = button(t("flash.net.switch"), async () => {
					go.disabled = true;
					const r = await toSerial();
					say(t(r.back ? "flash.net.switched" : "flash.net.switch_unseen"), r.back ? "info" : "warn");
				});
				// a cable whose USB ID isn't in CABLES: every port, from here on in this visit
				const all = h("a", { href: "#", onclick: (ev) => { ev.preventDefault(); S.everyPort = true; again(); } }, t("flash.c7.connect.all_ports"));
				messages.firstChild?.append(...(S.everyPort ? [] : [h("p", {}, all)]), h("p", {}, go), h("p", { class: "small" }, t("flash.net.not_secure")));
				return null;
			}
		}
		const info = port.getInfo?.() || {};
		cable = !(info.usbVendorId === RFOUNDRY_USB.usbVendorId && info.usbProductId === RFOUNDRY_USB.usbProductId);
		diag.note(known ? "port known" : "port chosen", { cable, ...info });
		stream = known?.stream || await SerialStream.open(port);
	}
	const tr = new CpsSerial(stream, { cable });
	try {
		const { radio, probe } = await tr.identify(S.radios);
		diag.note("radio found", { radio: radio.id, board: probe.board, git: probe.git, features: probe.features });
		// dbKnown: the radio's ID database is the model's (read or written since the model was loaded)
		S.conn = { transport: tr, radio: sizedRadio(tr), probe, image: null, uid: null, cable, dbKnown: false };
		// the radio's own list of its Settings rows (menusettings.js), kept for the next time without a radio
		S.conn.settings = await fetchSettings(tr.link).catch(() => null);
		if (S.conn.settings?.length) keepSettings(S.conn.settings);
		return S.conn;
	} catch (e) {
		await tr.close();
		throw e;
	}
}

// The radio as radios.json has it, its codeplug's room cut to what this one says it has (transport.js end), so the ID
// database is sized for it
function sizedRadio(tr) {
	const r = tr.radio, cp = r.codeplug;
	return tr.end < cp.end - cp.base ? { ...r, codeplug: { ...cp, end: cp.base + tr.end } } : r;
}

function radioError(e) {
	if (e instanceof TransportError) {
		const p = { ...e.params };
		if (typeof p.addr === "number") p.addr = `0x${p.addr.toString(16).toUpperCase()}`;
		return t(`editor.radio_err.${e.code}`, p);
	}
	if (e instanceof FastError && e.status === "no answer") return t("editor.radio_err.no_answer");
	if (noDeviceChosen(e)) return null;	// the user closed the port chooser
	// the browser's own serial errors (a port another program holds, a radio unplugged): what to do, then its words
	const key = browserErrorKey(e);
	if (key) return `${t(key)} (${e.message})`;
	return t("editor.radio_err.other", { error: e?.message || String(e) });
}

// A failure with a radio: into the log and the console with what was being done, then shown with the way to report it
async function fail(stage, e) {
	const rec = diag.error(stage, e);
	await dropConnection();
	const msg = radioError(e);
	if (msg) say(msg, "bad", { report: rec });
}

// A radio fresh from its original firmware may still hold that firmware's data where RadioFoundry keeps its settings: it then
// refuses every write (settings-store.md 5). Offer to prepare it, then claim a foreign ID database range; true when the
// radio can take the write
async function ensureStorage(c) {
	if (c.storage?.region === "ours" && (!c.storage.rangeForeign || c.rangeTried)) return true;
	c.storage = await c.transport.storage();
	diag.note("storage region", c.storage);
	if (c.storage?.region === "foreign" && !await claimRegion(c)) return false;
	if (c.storage?.region === "ours" && c.storage.rangeForeign && !c.rangeTried) {
		// the ID database's range holds foreign data: claimed without asking, as the flasher does after an update; until
		// then the radio offers the database less room. One try a connection, so a range that won't mount isn't erased
		// again before every write
		c.rangeTried = true;
		const done = await c.transport.claimStorage().catch(() => false);
		diag.note("storage range claim", { done });
		c.storage = { ...c.storage, rangeForeign: !done };
	}
	return true;
}

// The settings region, after the user agrees; c.storage read again after it, since the range reads as ours only once
// the region is. False when the user declines
async function claimRegion(c) {
	const go = await new Promise((resolve) => {
		let ok = false;
		dialog(t("editor.storage.title"), [h("p", {}, t("editor.storage.text", { radio: c.radio.name })), h("p", {}, t("editor.storage.text2"))],
			t("editor.storage.prepare"), (close) => { ok = true; close(); }, () => resolve(ok));
	});
	if (!go) return false;
	const done = await withProgress(t("editor.storage.preparing", { radio: c.radio.name }), async (bar) => {
		bar.set(0, 1);
		return c.transport.claimStorage();
	});
	diag.note("storage claim", { done });
	if (!done) throw new TransportError("storage_claim_failed");
	c.storage = (await c.transport.storage()) ?? { region: "ours" };
	say(t("editor.storage.done", { radio: c.radio.name }), "ok");
	c.prepared = true;	// said again with the write's outcome, which replaces this message
	return true;
}

async function withProgress(title, fn) {
	const bar = progressBar();
	const ctrl = new AbortController();
	const d = dialog(title, [bar.el], null, null, () => ctrl.abort(), { cancel: t("editor.stop") });
	try {
		return await fn(bar, ctrl.signal);
	} finally {
		d.close();
	}
}

// One radio operation at a time. Connecting shows no dialog while it probes (up to 2 s), so a second click on Read
// started a second connection to the same port: it failed with "The port is already open", and its failure dropped
// the first connection too
let radioBusy = false;
async function exclusive(fn) {
	if (radioBusy) return diag.note("radio busy: click ignored");
	radioBusy = true;
	try {
		return await fn();
	} finally {
		radioBusy = false;
	}
}

// The radio on the line now. A write sends only the bytes that differ from c.image, so c.image must be this radio's:
// a programming cable stays open while one radio is swapped for the next, and the bytes the last one had are not the
// new one's. A different chip UID, or none (firmware that doesn't say), drops c.image and the write reads first
async function onLine(c) {
	const uid = await c.transport.who(S.radios);
	c.radio = sizedRadio(c.transport);
	if (c.image && (!uid || uid !== c.uid)) {
		diag.note("radio changed: read before write", { was: c.uid, now: uid });
		c.image = null;
		c.dbKnown = false;
		S.areaSource = null;
	}
	// this radio's bytes from an earlier session (files.js): only with the fast protocol, which trusts a block of it
	// only where the radio's CRC matches; the CPS would trust it whole
	if (uid !== c.cacheUid) {
		const bytes = uid && c.transport.fast ? await loadRadioImage(uid) : null;
		c.cache = bytes ? new CodeplugImage(bytes) : null;
		c.cacheUid = uid;
		if (c.cache) diag.note("radio image from an earlier session", { bytes: bytes.length });
	}
	c.uid = uid;
}

// The radio's bytes as now known kept for the next session; the ID database's from the cache when this session
// didn't read it (the fast protocol checks each block anyway)
function keepRadioImage(c) {
	if (!c.uid || !c.transport.fast || !c.image) return;
	let img = c.image;
	if (!c.dbKnown && c.cache) {
		img = c.image.clone();
		for (const [a, b] of iddbRanges(c.cache)) {
			img.ensure(b);
			img.bytes.set(c.cache.bytes.subarray(a, b), a);
		}
	}
	c.cache = img.clone();
	saveRadioImage(c.uid, c.cache.bytes);
}

// The offer to convert a format N database to C, after a read: at most once in 12 hours for each radio model,
// whatever the answer (a converted database isn't offered again anyway)
const CONVERT_QUIET = 12 * 3600 * 1000;

function convertDue(radio) {
	const key = `rfoundry-editor-iddb-convert:${radio}`;
	try {
		if (Date.now() - Number(localStorage.getItem(key) || 0) < CONVERT_QUIET) return false;
		localStorage.setItem(key, String(Date.now()));
	} catch { /* without storage the offer comes after every read */ }
	return true;
}

// A read of the ID database expected to take this long or longer (seconds) is offered, not made
const IDDB_ASK = 20;

function askIddb(c, db, bytes, seconds) {
	return new Promise((done) => {
		let yes = false;
		dialog(t("editor.iddb_read.title"), [h("p", {}, t("editor.iddb_read.text", { radio: c.radio.name, n: db.count,
			size: kb(bytes), time: duration(seconds) })), h("p", {}, t("editor.iddb_read.skip_help"))],
		t("editor.iddb_read.read"), (close) => {
			yes = true;
			close();
		}, () => done(yes), { cancel: t("editor.iddb_read.skip") });
	});
}

const kb = (n) => n >= 1e6 ? `${(n / 1048576).toFixed(1)} MB` : `${Math.ceil(n / 1024)} KB`;

function duration(s) {
	return s < 90 ? t("editor.about_seconds", { n: Math.ceil(s / 5) * 5 }) : t("editor.about_minutes", { n: Math.round(s / 60) });
}

// The ID database a read skipped, read now into the codeplug (the DMR ID Database tab's button)
// The radio on the line holds the codeplug last read from it (img): its regions read again and compared
async function sameCodeplug(c, img) {
	const now = await withProgress(t("editor.reading", { radio: c.radio.name }), (bar, signal) =>
		c.transport.read({ iddb: false, signal, cache: img, progress: (n, total) => bar.set(n, total) }));
	const at = (x, a, b) => x.bytes.subarray(a, Math.min(b, x.bytes.length));
	return regionsFor(c.radio).every(([a, b]) => equal(at(now, a, b), at(img, a, b)));
}

function readSkippedIddb() {
	return exclusive(async () => {
		const c = S.conn;
		try {
			if (!c?.image || !S.iddbSkipped || S.iddbChanged) return;
			const [was, known] = [c.image, c.dbKnown];
			await onLine(c);
			// firmware that doesn't give its chip UID: the codeplug read again (with the fast protocol only the blocks that
			// changed move) and unchanged is the same radio
			if (!c.image && !c.uid && await sameCodeplug(c, was)) {
				c.image = was;
				c.dbKnown = known;
			}
			if (!c.image) return say(t("editor.iddb_read.swapped"), "warn");
			// the header from the radio, not from c.image: a write since the read left the model's erased header there
			const img = await withProgress(t("editor.reading_iddb", { radio: c.radio.name }), async (bar, signal) =>
				c.transport.readIddb(await c.transport.readIddbHeader({ signal }), { signal, cache: c.image,
					progress: (n, total) => bar.set(n, total) }));
			// the database's bytes into the codeplug being edited (its other edits kept) and into the radio's as last read
			if (dbHeader(img.bytes)) {
				for (const [a, b] of iddbRanges(img)) {
					for (const dst of [S.model.base, c.image]) {
						dst.ensure(b);
						dst.bytes.set(img.bytes.subarray(a, b), a);
					}
				}
			}
			S.model.iddb = dbHeader(S.model.base.bytes);
			c.dbKnown = true;
			keepRadioImage(c);
			S.iddbSkipped = null;
			diag.note("iddb read", { bytes: img.bytes.length });
			refresh();
			draftSoon();
		} catch (e) {
			await fail("read ID database", e);
		}
	});
}

async function readRadio() {
	const go = () => exclusive(async () => {
		try {
			const c = await connect(readRadio);
			if (!c) return;
			await onLine(c);
			// the ID database can be megabytes: its header first, and a long read of it offered, not made. Then one read
			// (one progress bar) of the codeplug and, when wanted, the database
			// a database known from this session, or from an earlier one's image with the same header: only changed blocks move
			const head = await c.transport.readIddbHeader();
			const cached = (!!c.image && c.dbKnown) || (!!c.cache && equal(c.cache.bytes.subarray(IDDB_HEADER[0], IDDB_HEADER[1]),
				head.bytes.subarray(IDDB_HEADER[0], IDDB_HEADER[1])));
			const db = dbHeader(head.bytes);
			const dbBytes = c.transport.iddbBytes(head);
			const rate = c.rate || (c.cable ? 9000 : 30000);
			const seconds = cached ? 0 : Math.ceil(dbBytes / rate);
			const readDb = dbBytes > 0 && (seconds < IDDB_ASK || await askIddb(c, db, dbBytes, seconds));
			const t0 = performance.now(), moved = c.transport.moved;
			// the header just read serves as the cache for its own block on a first read
			const img = await withProgress(t("editor.reading", { radio: c.radio.name }), (bar, signal) =>
				c.transport.read({ iddb: readDb, signal, cache: c.image || c.cache || head, progress: (n, total) => bar.set(n, total) }));
			// how fast this radio and cable read, for the next estimate (a read from the cache says nothing): by the bytes
			// that crossed the link, not the progress, which also counts blank blocks the fast protocol skips. A read of a
			// few blocks is mostly round trips: too few to tell
			const took = c.transport.moved - moved;
			if (!c.image && took >= 65536) c.rate = took / Math.max(0.25, (performance.now() - t0) / 1000);
			diag.note("read done", { bytes: img.bytes.length, iddb: readDb, dbBytes, seconds });
			c.image = img.clone();
			c.dbKnown = !db || readDb;
			keepRadioImage(c);
			if (db && !readDb) {
				// the model without the database (its header erased): a write leaves the radio's as it is
				img.bytes.fill(0xFF, IDDB_HEADER[0], IDDB_HEADER[1]);
			}
			load(decode(img), `${c.radio.id}-codeplug`, { fromRadio: true });
			S.iddbSkipped = db && !readDb ? { count: db.count, bytes: dbBytes, seconds } : null;
			if (S.iddbSkipped) refresh();
			say(t("editor.read_done", { radio: c.radio.name, channels: S.model.channels.length, contacts: S.model.contacts.length }), "ok");
			// the database's format against what this radio's firmware reads (iddb-compact.md 6)
			const fmt = S.model.iddb?.format;
			if (fmt === "C" && !c.transport.compact) {
				S.iddbChanged = true;
				say(t("editor.iddb.old_radio_reads_none"), "warn");
			} else if (fmt === "N" && c.transport.compact && convertDue(c.radio.id)) {
				confirmDialog(t("editor.iddb.upgrade", { radio: c.radio.name }), t("editor.iddb.convert"), upgradeIddb,
					{ onClose: () => offerUpdate(c) });
				return;
			}
			offerUpdate(c);
		} catch (e) {
			await fail("read codeplug", e);
		}
	});
	if (S.dirty) confirmDialog(t("editor.read_confirm"), t("editor.read"), go);
	else go();
}

// Features a newer release may add that change what the editor can do with the radio, with what each gains
const UPDATE_GAINS = ["CPS_FAST", "IDDB_COMPACT", "DMR_TRUNK", "P25", "P25_TRUNK", "NXDN"];
let releaseList = null;

// After a read: a newer release for this radio (releases.json, updateFor), offered once per tab for each radio, running
// build and release
async function offerUpdate(c) {
	const v = c.transport.probe?.version || {};
	const gitTime = Number(v.git_time) || 0;
	if (!v.release && !gitTime) return;
	if (!releaseList) {
		try {
			releaseList = (await (await fetch(`${ROOT}data/releases.json`)).json()).releases || [];
		} catch {
			return;
		}
	}
	const rel = updateFor(releaseList, c.radio.id, v.release, gitTime);
	if (!rel) return;
	// a release by its name, any other build by its commit and that commit's date
	const running = v.release || t("editor.update.build", { git: v.git, date: fmtDate(new Date(gitTime * 1000), { dateStyle: "medium" }) });
	const key = `rfoundry-editor-update:${c.radio.id}:${v.release || v.git}:${rel.version}`;
	try {
		if (sessionStorage.getItem(key)) return;
		sessionStorage.setItem(key, "1");
	} catch { /* without storage the offer comes after every read */ }
	const has = String(c.transport.probe.features || "").split(",");
	const gains = UPDATE_GAINS.filter((f) => String(rel.features || "").split(",").includes(f) && !has.includes(f));
	diag.note("update offered", { running: v.release || v.git, release: rel.version, gains });
	const body = [h("p", {}, t("editor.update.text", { radio: c.radio.name, version: rel.title || rel.version, running }))];
	if (gains.length) body.push(h("p", {}, t("editor.update.gains")), h("ul", {}, ...gains.map((f) => h("li", {}, t(`editor.update.gain.${f}`)))));
	dialog(t("editor.update.title"), body, t("editor.update.go"), async (close) => {
		// the flasher's tab needs the port: this one lets go of it (opened first, in the click, so no popup blocker stops it)
		window.open(`${HOME}index.html#update`, "_blank", "noopener");
		close();
		if (S.conn === c) await dropConnection();
	}, () => {}, { cancel: t("editor.update.later") });
}

function writeRadio() {
	return exclusive(planWrite);
}

async function planWrite() {
	const errors = problems().filter((p) => p.level === "error");
	if (errors.length) {
		say(t("editor.err.fix_first", { n: errors.length }), "bad");
		return show("problems");
	}
	let stage = "connect";
	try {
		const c = await connect(writeRadio);
		if (!c) return;
		stage = "prepare radio";
		if (!await ensureStorage(c)) return;
		stage = "encode codeplug";
		const file = encode(S.model);
		stage = "check radio";
		await onLine(c);
		if (!c.image) {
			stage = "read before write";
			c.image = await withProgress(t("editor.comparing", { radio: c.radio.name }), (bar, signal) =>
				c.transport.read({ iddb: false, signal, progress: (n, total) => bar.set(n, total) }));
		}
		// the ID database goes when it was edited, or when this radio's may differ: a file or draft opened since, or
		// another radio on the cable. The fast protocol then sends only its blocks that differ
		const iddb = S.iddbChanged || (!!dbHeader(file.bytes) && !c.dbKnown);
		// a compact database to a radio that reads only format N goes as format N (iddb-compact.md 6)
		let older = null;
		if (iddb && dbHeader(file.bytes)?.format === "C" && !c.transport.compact) older = convertDb(file, "N", { end: c.transport.end });
		// a database past this radio's room (a file or draft made for a bigger radio, or built with no radio chosen) is
		// never sent: it is offered cut to fit, or removed
		if (iddb && !older && idDbEnd(file.bytes) > c.transport.end) return offerFit(c);
		stage = "plan write";
		// the same codeplug with this radio's own name, ID and boot text kept, and what each would send
		// (compared byte for byte: two plans can send the same number of bytes. The second is planned only when there
		// is something to keep: each plan is a pass over every block's CRC)
		// An opened file (including a restored draft) is a replacement, not an edit of this radio's keys.
		// Using its bytes as a merge baseline silently drops unchanged channel tags and trunking systems.
		areaForWrite(file.bytes, c.image.bytes, S.areaSource === c ? S.model.base?.bytes : null);
		const kept = keepIdentity(file, c.image);
		const differs = IDENTITY.some(([a, b]) => kept.bytes.subarray(a, b).some((x, i) => x !== file.bytes[a + i]));
		const plans = { file: await c.transport.plan(file, c.image, { iddb, cache: c.cache }) };
		plans.kept = differs ? await c.transport.plan(kept, c.image, { iddb, cache: c.cache }) : plans.file;
		let keep = keepPref() && differs;
		const choice = () => (keep ? { want: kept, ...plans.kept } : { want: file, ...plans.file });
		diag.note("write plan", { bytes: choice().bytes, sectors: choice().plan.length, iddb, keep });
		const prepared = c.prepared ? `${t("editor.storage.done", { radio: c.radio.name })} ` : "";
		c.prepared = false;
		// by the plan, not its bytes: a block written blank counts no bytes
		if (!choice().plan.length) return say(prepared + t("editor.write_nothing", { radio: c.radio.name }), "ok");
		const summary = h("p", {});
		const summarize = () => {
			const { bytes } = choice();
			const text = [t("editor.write_summary", { radio: c.radio.name, bytes: fmtNum(bytes), seconds: estimate(bytes, c.cable, choice().blocks) })];
			// no database in the file: its header goes erased, and the radio's database with it
			if (iddb) text.push(dbHeader(file.bytes) ? t(c.transport.fast ? "editor.write_iddb_fast" : "editor.write_iddb", { n: dbHeader(file.bytes).count }) : t("editor.write_iddb_erase"));
			if (older) text.push(t("editor.write_iddb_older"));
			if (older?.dropped) text.push(t("editor.write_iddb_cut", { dropped: fmtNum(older.dropped) }));
			summary.textContent = text.join(" ");
		};
		summarize();
		const body = [summary];
		// offered only when the radio's identity differs from the file's: otherwise there's nothing to keep
		if (differs) {
			const g = decodeGeneral(c.image.bytes), none = t("editor.keep_identity_none");
			const box = h("input", { type: "checkbox", checked: keep, onchange: () => {
				keep = box.checked;
				keepPref(keep);
				summarize();
			} });
			body.push(h("label", {}, box, " ", t("editor.keep_identity")),
				h("p", { class: "small muted" }, t("editor.keep_identity_help", { name: g.radioName || none, id: g.dmrId || none })));
		}
		dialog(t("editor.write"), body, t("editor.write"), (close) => {
			close();
			writeChosen(c, choice(), iddb, prepared);
		});
	} catch (e) {
		await fail(stage, e);
	}
}

// The ID database rewritten in format C for a radio that reads it, as one undoable change; Write to Radio sends it
function upgradeIddb() {
	let r = null;
	change(t("editor.iddb.convert"), () => {
		r = convertIddb(S.model, "C", iddbEnd(S.conn?.radio));
		return r ? undefined : false;
	});
	if (!r) return;
	S.iddbChanged = true;
	say(t("editor.iddb.converted", { n: r.count }), "ok");
}

// The ID database cut to the names this radio has room for, or removed when the editor can't read its records, as
// one undoable change; then the write starts again
function offerFit(c) {
	const db = S.model.iddb;
	const cut = db?.format === "N" || db?.format === "C";
	const label = t(cut ? "editor.iddb.fit" : "editor.rid.remove_db");
	confirmDialog(t("editor.iddb.too_big", { n: fmtNum(db?.count ?? 0), radio: c.radio.name }), label, () => {
		let r = null;
		change(label, () => {
			if (cut) r = fitIddb(S.model, c.transport.end);
			else eraseIddb(S.model);
		});
		S.iddbChanged = true;
		if (r) say(t("editor.iddb.fitted", { n: fmtNum(r.count), dropped: fmtNum(r.dropped) }), "warn");
		writeRadio();
	});
}

// Whether the last write kept the radio's own identity: remembered in this browser for the next radio
function keepPref(v) {
	const k = "rfoundry-editor-keep-identity";
	try {
		if (v === undefined) return localStorage.getItem(k) === "1";
		localStorage.setItem(k, v ? "1" : "0");
	} catch {
		// private mode: not remembered
	}
	return !!v;
}

function writeChosen(c, { want }, iddb, prepared) {
	return exclusive(async () => {
		let step = "write codeplug";
		try {
			const res = await withProgress(t("editor.writing", { radio: c.radio.name }), async (bar, signal) => {
				// the CPS rewrites the whole codeplug with a database; the fast protocol checks every block's CRC itself
				const r = await c.transport.write(want, iddb && !c.transport.fast ? null : c.image, { iddb, signal, cache: c.cache, progress: (n, total) => bar.set(n, total, t("editor.progress.write")) });
				step = "verify codeplug";
				await c.transport.verify(want, r.plan, { progress: (n, total) => bar.set(n, total, t("editor.progress.verify")) });
				step = "finish write";
				await c.transport.finish();
				return r;
			});
			diag.note("write done", { bytes: res.bytes, sectors: res.sectors });
			c.image = want.clone();
			if (iddb) c.dbKnown = true;
			keepRadioImage(c);
			S.iddbChanged = false;
			S.model.base = want;
			S.areaSource = c;
			S.model.iddb = dbHeader(want.bytes);	// format N when it went to a radio that reads only that
			S.dirty = false;
			refresh();
			say(prepared + t("editor.write_done", { radio: c.radio.name, bytes: fmtNum(res.bytes) }), "ok");
		} catch (e) {
			await fail(step, e);
		}
	});
}

async function dropConnection() {
	if (!S.conn) return;
	S.lastRadioImage = S.conn.image || S.lastRadioImage;	// a bug report can still offer it
	await S.conn.transport.close();
	S.conn = null;
	refresh();
}

// --- Undo ---

function undo() {
	if (S.history.undo(S.model) !== null) {
		S.dirty = true;
		refresh();
		draftSoon();
	}
}

function redo() {
	if (S.history.redo(S.model) !== null) {
		S.dirty = true;
		refresh();
		draftSoon();
	}
}

document.addEventListener("keydown", (e) => {
	if (!(e.ctrlKey || e.metaKey) || e.target.closest("input, select, textarea, dialog")) return;
	const k = e.key.toLowerCase();
	if (k === "z" && !e.shiftKey) {
		e.preventDefault();
		undo();
	} else if ((k === "z" && e.shiftKey) || k === "y") {
		e.preventDefault();
		redo();
	}
});

// --- Dialogs ---

function dialog(title, body, okLabel, onOk, onClose = () => {}, { cancel = t("editor.cancel"), primary = true } = {}) {
	const d = h("dialog", { class: "confirm editor-dialog" });
	const close = () => d.close();
	const acts = h("div", { class: "confirm-actions" }, button(cancel, close));
	if (okLabel) acts.append(button(okLabel, () => onOk(close), { primary }));
	d.append(h("h2", {}, title), ...body, acts);
	d.addEventListener("close", () => {
		d.remove();
		onClose();
	});
	document.body.append(d);
	d.showModal();
	return d;
}

function confirmDialog(text, okLabel, onOk, { onClose = () => {}, ...opts } = {}) {
	return dialog(okLabel, [h("p", {}, text)], okLabel, (close) => {
		close();
		onOk();
	}, onClose, opts);
}

// --- What other modules (CSV, YAML, contacts) get from the page ---

function api() {
	return {
		get model() { return S.model; },
		t, h, button, notice, say, change, load, refresh, download, dialog, confirmDialog,
		get fileName() { return S.fileName; },
		get tab() { return S.tab; },
		show,
		get radio() { return S.conn?.radio || null; },
		get features() { return features(); },
		// whether the connected radio reads a format C ID database; null without a radio
		get compact() { return S.conn ? S.conn.transport.compact : null; },
		upgradeIddb,
		get radios() { return S.radios; },
		root: ROOT,
		markIddb() {
			S.iddbChanged = true;
			S.iddbSkipped = null;
		},
		// the radio's ID database when a read skipped it ({count, bytes, seconds}), and reading it now
		get iddbSkipped() { return S.iddbSkipped; },
		readSkippedIddb,
		encode: () => encode(S.model),
		decode, numberAll,
	};
}

// --- Start ---

// What a bug report says about the editor: no names, callsigns or IDs (automatic error reports carry it too)
function reportContext() {
	const c = S.conn, m = S.model;
	return {
		sim: S.sim,
		radio: c ? { id: c.radio?.id, board: c.probe?.board, git: c.probe?.git, features: c.probe?.features, codec: c.probe?.codec, cable: c.cable, storage: c.storage?.region } : null,
		codeplug: m ? { channels: m.channels.length, zones: m.zones.length, contacts: m.contacts.length, iddb: m.iddb?.count || 0,
			dirty: S.dirty, iddbChanged: S.iddbChanged, errors: problems().filter((p) => p.level === "error").length } : null,
		tab: S.tab,
	};
}

// What the user may add to a report: the codeplug being edited and the one last read from the radio
function reportCodeplug(image) {
	const copy = image.clone();
	withoutSecrets(copy.bytes);
	return saveBytes(copy);
}

function reportFiles() {
	const out = [];
	if (S.model) out.push({ name: "codeplug-edited.bin", label: t("report.attach_codeplug"), data: () => reportCodeplug(encode(S.model)) });
	const radio = S.conn?.image || S.lastRadioImage;
	if (radio) out.push({ name: "codeplug-radio.bin", label: t("report.attach_radio"), data: () => reportCodeplug(radio) });
	return out;
}

async function start() {
	initReporting({ tool: "editor", context: reportContext, attachments: reportFiles });
	root.replaceChildren(h("div", { class: "ed-head" }, toolbar, status), messages, tabs, view);
	try {
		const r = await fetch(`${ROOT}data/radios.json`);
		S.radios = (await r.json()).radios || [];
	} catch {
		S.radios = [];
	}
	const draft = await loadDraft();
	if (draft?.bytes) {
		load(decode(imageFrom(draft.bytes)), draft.name || "codeplug");
		S.dirty = !!draft.dirty;
		refresh();
		say(t("editor.draft_restored", { time: fmtDate(new Date(draft.at), { dateStyle: "medium", timeStyle: "short" }) }), "info");
	} else load(empty(), "codeplug");
	if (!serialSupported() && !S.sim) say(t("editor.no_serial"), "info");
	if (S.sim) say(t("editor.sim"), "info");
}

start();

export { S, refLabel };
