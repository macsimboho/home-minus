import QtQuick 2.4
import QtGraphicalEffects 1.0

// Settings over what's playing (opened by ControlCenterView.qml): Home+'s two panes, as it draws them
// (sheet.c: draw_split, draw_row; the same sizes), its pages on the left and the one on show on the right,
// with its keys (settings.c: settings_keydown). The service has the pages and changes a row when asked
// (settings.js): this draws them and says which row. A row that can't be done over an app opens Home+; one
// that `closes` closes the panel once the service has done it (what it opened is under the panel).
Item {
    id: panel
    anchors.fill: parent

    property var view              // ControlCenterView.qml
    property var pages: []         // the service's pages (settings.js: state())
    property int cat: 0            // the page on show
    property bool side: true       // the focus is on the list of pages; else on row `index` of the page
    property int index: 0
    property int first: 0          // the row at the top of the list
    property bool choiceOpen: false
    property int choiceIndex: 0
    property var choiceOptions: []
    property var choiceRow: null
    property var changes: []       // what's been pressed and not yet answered: the first is on its way
    property string problem: ""    // a change that didn't work says so in the hint's place
    property real holdRatio: 0     // 0..1 while holding OK on a resizable Control Center row
    property alias rowItems: rowRepeater

    // Home+'s two panes (home.h: SPLIT_*, SWATCH_D; settings.c: SWATCH_PITCH; its list's words at 29 px)
    readonly property int splitW: 1600
    readonly property int splitH: 860
    readonly property int splitSide: 460
    readonly property int splitCat: 64
    readonly property int splitCatGap: 6
    readonly property int splitRow: 96
    readonly property int splitGap: 12
    readonly property int splitTitlePx: 40
    readonly property int splitDescPx: 24
    readonly property int splitHintPx: 22
    readonly property int swatchD: 34
    readonly property int switchW: 68
    readonly property int switchH: 38
    readonly property int switchD: 30
    readonly property int swatchPitch: 50
    readonly property int catPx: 29
    readonly property int pad: view.sheetPad
    readonly property int rad: 28 + pad // corners concentric with the rows
    readonly property int step: splitRow + splitGap

    readonly property var page: pages[cat] || ({ id: "", name: "", about: "", body: "", rows: [] })
    readonly property var rows: page.rows
    readonly property var row: rows[index] || ({})
    readonly property string hint: panel.side
        ? (view.tr("Close") + " · " + view.tr("Open"))
        : (row.kind === "home" ? (view.tr("Open") + " · " + view.tr("Back"))
            : ((rowCanHold ? view.tr("Resize") + " · " : "") + view.tr("Select") + " · " + view.tr("Back")))

    readonly property bool ccPreviewPage: page.id === "controlCenter"
    readonly property bool rowCanHold: !side && ccPreviewPage && row && row.id && row.id.indexOf("cc-") === 0 && !!row.on && Array.isArray(row.sizes) && row.sizes.length > 1
    readonly property bool ccPreviewChoice: choiceOpen && choiceRow && choiceRow.id && choiceRow.id.indexOf("ccsize-") === 0
    readonly property string ccPreviewCid: {
        if (ccPreviewChoice) return choiceRow.id.slice(7);
        if (ccPreviewPage && !side && row && row.id) {
            if (row.id.indexOf("cc-") === 0) return row.id.slice(3);
            if (row.id.indexOf("ccsize-") === 0) return row.id.slice(7);
        }
        return "";
    }
    readonly property var ccPreviewLayout: {
        var list = (view && view.cc && view.cc.controls) || [];
        var overCid = ccPreviewChoice ? choiceRow.id.slice(7) : "";
        var overOpt = ccPreviewChoice && choiceOptions[choiceIndex] ? choiceOptions[choiceIndex].opt : "";
        var maxR = 10, used = [], items = [], over = false, r, c, yy, xx;
        for (r = 0; r < maxR; r++) used.push([0, 0, 0, 0]);
        for (var i = 0; i < list.length; i++) {
            var it = list[i], sz = (overCid && it.id === overCid && overOpt) ? overOpt : it.size;
            var w = (sz === "wide" || sz === "large") ? 2 : 1, h = (sz === "tall" || sz === "large") ? 2 : 1;
            var pr = -1, pc = -1;
            for (r = 0; r + h <= maxR && pr < 0; r++) {
                for (c = 0; c + w <= 4 && pr < 0; c++) {
                    var ok = true;
                    for (yy = r; yy < r + h; yy++)
                        for (xx = c; xx < c + w; xx++) if (used[yy][xx]) ok = false;
                    if (!ok) continue;
                    for (yy = r; yy < r + h; yy++)
                        for (xx = c; xx < c + w; xx++) used[yy][xx] = 1;
                    pr = r; pc = c;
                }
            }
            if (pr >= 0 && pr + h > 7) over = true;
            if (pr >= 0) items.push({ id: it.id, col: pc, row: pr, w: w, h: h, icon: it.icon || "controls",
                active: !!it.active, hl: it.id === ccPreviewCid });
        }
        var rowsUsed = 1;
        for (i = 0; i < items.length; i++) if (items[i].row + items[i].h > rowsUsed) rowsUsed = items[i].row + items[i].h;
        return { items: items, rows: rowsUsed, over: over };
    }

    // as many rows as fit above the bottom-right prompt pills (sheet.c: split_rows)
    readonly property real listTop: pageAbout.y + pageAbout.height + 28 + (body.visible ? body.height + 6 + 18 : 0)
    readonly property int fit: Math.floor((box.height - pad - 44 - 16 - listTop + splitGap) / step)
    readonly property int shown: rows.length < fit ? rows.length : Math.max(fit, 1)

    property real scroll: first
    Behavior on scroll { enabled: !panel.side && !panel.view.still; NumberAnimation { duration: panel.view.standard; easing.type: Easing.OutCubic } }

    property real t: view.listKind === 4 ? 1 : 0 // (closing, it goes with the panel)
    Behavior on t { NumberAnimation { duration: panel.view.standard; easing.type: Easing.OutCubic } }
    visible: t > 0.01
    opacity: view.fadeIn(view.shown)

    // ---- the service's pages

    // Settings, on the list of pages, or with the focus in page `to`
    function open(to) {
        view.host.call("settings", {}, function (a) {
            if (view.closing) return;
            if (a.returnValue === false) {
                view.problem = view.tr("The TV didn’t do that");
                return;
            }
            pages = a.pages;
            view.follow(a.prefs, a.frame);
            problem = "";
            var targetIdx = pageOf(to);
            if (targetIdx < 0 && to === "accessibility") targetIdx = pageOf("display");
            showPage(Math.max(0, targetIdx));
            if (targetIdx >= 0) enter();
            view.listKind = 4;
        });
    }

    function pageOf(id) {
        for (var i = 0; i < pages.length; i++) if (pages[i].id === id) return i;
        return -1;
    }

    function rowOf(id) {
        for (var i = 0; i < rows.length; i++) if (rows[i].id === id) return i;
        return -1;
    }

    // the pages again: on the same row, if it's still there (a look's choice comes and goes)
    function load(a) {
        var was = page.id, at = row.id;
        pages = a.pages;
        view.follow(a.prefs, a.frame);
        cat = Math.max(0, pageOf(was));
        index = rowOf(at) >= 0 ? rowOf(at) : Math.max(0, Math.min(index, rows.length - 1));
        keep();
    }

    // One change at a time, in order: each is made from what the one before left, and two requests at once
    // needn't reach the service in the order they were sent
    function change(r, dir) {
        problem = "";
        if (r.kind === "toggle") {
            r.on = !r.on;
            pages = pages.slice();
        }
        changes.push({ row: r.id, dir: (dir && typeof dir === "object") ? undefined : dir, pick: (dir && typeof dir === "object") ? dir.pick : undefined,
            closes: r.closes === true, isToggle: r.kind === "toggle", wasOn: !r.on });
        if (changes.length === 1) sendChange();
    }

    function sendChange() {
        var c = changes[0];
        var req = { row: c.row };
        if (c.pick !== undefined) req.pick = c.pick;
        else req.dir = c.dir;
        view.host.call("settings", req, function (a) {
            changes.shift();
            if (a.returnValue === false) {
                problem = view.tr("The TV didn’t do that"); // (as it was: nothing has changed)
                if (c.isToggle) {
                    var target = rowOf(c.row);
                    if (target >= 0) { rows[target].on = c.wasOn; pages = pages.slice(); }
                }
            }
            else if (c.closes) return view.close(); // (what it opened is under the panel; what's still to send goes with it)
            else load(a);
            if (changes.length) sendChange();
        });
    }

    // ---- moving (settings.c: settings_keydown, settings_enter; util.c: keep_in_view)

    function keep() {
        var margin = shown > 4 ? 1 : 0, f = first;
        if (f > index - margin) f = index - margin;
        if (f < index + margin - (shown - 1)) f = index + margin - (shown - 1);
        if (f > rows.length - shown) f = rows.length - shown;
        first = Math.max(0, f);
    }

    function showPage(c) {
        if (c < 0 || c >= pages.length) return;
        cat = c;
        side = true;
        index = first = 0;
    }

    // from the list into the page on show (App Tiles: on the look that's on)
    function enter() {
        var on = 0;
        for (var i = 0; i < rows.length; i++) if (rows[i].kind === "check" && rows[i].on) on = i;
        side = false;
        index = on;
        keep();
    }

    function openChoice(r) {
        var opts = r.options || [];
        if (!opts.length) return change(r, 1);
        choiceRow = r;
        choiceOptions = opts;
        choiceIndex = 0;
        for (var i = 0; i < opts.length; i++) if (opts[i].label === r.value) choiceIndex = i;
        choiceOpen = true;
    }

    function move(dx, dy) {
        problem = "";
        if (choiceOpen) {
            if (dy) {
                var cn = choiceOptions.length;
                var ct = Math.max(0, Math.min(cn - 1, choiceIndex + dy));
                if (ct !== choiceIndex) view.tick();
                choiceIndex = ct;
            }
            return;
        }
        if (side) {
            if (dy && cat + dy >= 0 && cat + dy < pages.length) {
                showPage(cat + dy);
                view.tick();
            } else if (dx > 0) {
                enter();
            }
        } else if (dy) {
            var to = Math.max(0, Math.min(rows.length - 1, index + dy));
            if (to !== index) view.tick();
            index = to;
            keep();
        } else if (row.kind === "tint" && dx) {
            view.tick();
            change(row, dx);
        } else if (dx < 0) {
            side = true;
        }
    }

    function sizeLabel(sz) {
        var m = { small: view.tr("1\u00d71"), wide: view.tr("2\u00d71"), tall: view.tr("1\u00d72"), large: view.tr("2\u00d72") };
        return m[sz] || sz;
    }

    function longPress() {
        holdRatio = 0;
        if (choiceOpen || !rowCanHold) return;
        var cid = row.id.slice(3), cur = row.currentSize || row.sizes[0], opts = [], k;
        for (k = 0; k < row.sizes.length; k++) opts.push({ opt: row.sizes[k], label: sizeLabel(row.sizes[k]) });
        choiceRow = { id: "ccsize-" + cid, cid: cid, label: row.label, value: sizeLabel(cur), isResize: true };
        choiceOptions = opts;
        choiceIndex = Math.max(0, row.sizes.indexOf(cur));
        choiceOpen = true;
    }

    function ok() {
        if (choiceOpen) {
            var opt = choiceOptions[choiceIndex];
            var r = choiceRow;
            if (opt && opt.disabled) {
                problem = opt.disabledReason || view.tr("Connect YouTube first");
                return;
            }
            choiceOpen = false;
            if (opt && r && r.isResize) {
                var list = (panel.view.cc && panel.view.cc.controls || []).map(function (c) {
                    return { id: c.id, size: c.id === r.cid ? opt.opt : c.size };
                });
                panel.view.run({ action: "layout", controls: list }, function () {
                    panel.view.host.call("settings", {}, panel.load);
                });
                return;
            }
            if (opt && r) change(r, { pick: opt.opt });
            return;
        }
        if (side) {
            enter();
        } else if (row.disabled && row.kind !== "home") {
            problem = row.disabledReason || "";
        } else if (row.kind === "choice") {
            openChoice(row);
        } else if (row.kind === "home") { // what can't be done over an app: Home+, on this page
            view.overlay({ event: "open", target: row.page });
            view.close();
        } else if (row.kind === "app") {
            view.overlay({ event: "open", app: row.app });
            view.close();
        } else if (row.kind) {
            change(row, row.kind === "tint" ? "next" : 1); // (Left and Right stop at the last colour; OK goes round)
        }
    }

    function back() {
        if (choiceOpen) choiceOpen = false;
        else if (side) view.listKind = 0;
        else side = true;
    }

    // ---- what's behind steps back, as behind a sheet

    Rectangle {
        anchors.fill: parent
        color: "black"
        opacity: 80 / 255 * panel.t
        MouseArea { anchors.fill: parent; hoverEnabled: true } // clicks behind it do nothing
    }

    Item {
        id: box
        width: panel.splitW
        height: panel.splitH
        x: (panel.width - width) / 2
        y: (panel.height - height) / 2
        opacity: panel.t
        scale: panel.view.still ? 1 : 0.96 + 0.04 * panel.t

        Glass {
            anchors.fill: parent
            radius: panel.rad
            sourceA: panel.view.pictureA; sourceB: panel.view.pictureB; fade: panel.view.fade
            live: panel.view.hasFrame
            solid: panel.view.solid; dim: panel.view.editDim; frost: 0
            screenX: box.x
            screenY: box.y
        }
        Rectangle { anchors.fill: parent; radius: panel.rad; color: Qt.rgba(16 / 255, 16 / 255, 20 / 255, 0.35) } // darker, as sheets are

        // ---- the list of pages, under Settings' name

        Text {
            id: title
            x: panel.pad + 24
            y: panel.pad
            text: panel.view.tr("Settings")
            color: "white"
            opacity: panel.view.textStatic / 255
            font.family: panel.view.fontSemi
            font.weight: Font.DemiBold
            font.pixelSize: panel.view.sheetTitlePx
        }
        Repeater {
            model: panel.pages.length
            delegate: Item {
                property var p: panel.pages[index] || ({})
                property bool f: panel.side && index === panel.cat
                x: panel.pad
                y: panel.pad + title.height + 32 + index * (panel.splitCat + panel.splitCatGap)
                width: panel.splitSide - panel.pad - panel.pad / 2
                height: panel.splitCat
                RectangularGlow { // focused, it lifts
                    visible: parent.f
                    x: 0; y: 8; width: parent.width; height: parent.height
                    glowRadius: 18; spread: 0.1; cornerRadius: height / 2 + glowRadius
                    color: "black"
                    opacity: 0.4
                }
                Rectangle { // focused: white; the page on show, while the focus is in it: a tint
                    anchors.fill: parent
                    radius: height / 2
                    color: parent.f ? panel.view.white : "white"
                    opacity: parent.f ? 1 : index === panel.cat ? 34 / 255 : 0
                }
                Image {
                    id: catGlyph
                    x: 24
                    anchors.verticalCenter: parent.verticalCenter
                    width: 34; height: 34
                    source: "glyphs/" + (parent.p.icon || "settings") + ".png"
                    smooth: true; mipmap: true; visible: false
                }
                Tint {
                    anchors.fill: catGlyph
                    src: catGlyph
                    color: parent.f ? panel.view.ink : "white"
                    opacity: parent.f ? 1 : panel.view.textStatic / 255
                }
                Text {
                    x: 24 + 34 + 18
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, parent.width - x - 24) // (in its pill, as Home+'s: settings.c)
                    elide: Text.ElideRight
                    text: parent.p.name || ""
                    color: parent.f ? panel.view.ink : "white"
                    opacity: parent.f ? 1 : panel.view.textStatic / 255
                    font.family: panel.view.fontMedium
                    font.weight: Font.Medium
                    font.pixelSize: panel.catPx
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !panel.view.sheet && !panel.view.closing
                    onPositionChanged: if (panel.view.pointerMoved(parent, mouse.x, mouse.y) && (!panel.side || panel.cat !== index)) panel.showPage(index)
                    onClicked: { panel.showPage(index); panel.view.ok(); }
                }
            }
        }
        Rectangle { x: panel.splitSide; y: panel.pad; width: 2; height: parent.height - 2 * panel.pad; color: Qt.rgba(1, 1, 1, 26 / 255) }

        // ---- the page on show: its name, a line on it, its words, its rows, and what the keys do

        Text {
            id: pageName
            x: pane.x
            y: panel.pad
            text: panel.page.name
            color: "white"
            opacity: panel.view.textStatic / 255
            font.family: panel.view.fontSemi
            font.weight: Font.DemiBold
            font.pixelSize: panel.splitTitlePx
        }
        Text {
            id: pageAbout
            x: pane.x
            y: pageName.y + pageName.height + 8
            text: panel.page.about
            color: "white"
            opacity: panel.view.textSecondary / 255
            font.family: panel.view.fontMedium
            font.weight: Font.Medium
            font.pixelSize: panel.view.sheetBodyPx
        }
        Column {
            id: body
            x: pane.x
            y: pageAbout.y + pageAbout.height + 28
            spacing: 6
            visible: !!panel.page.body
            Repeater {
                model: panel.page.body ? panel.page.body.split("\n") : []
                Text {
                    width: Math.min(pane.width, 900) // (as Home+ wraps it: sheet_body())
                    wrapMode: Text.Wrap
                    text: modelData
                    color: "white"
                    opacity: panel.view.textSecondary / 255
                    font.family: panel.view.fontMedium
                    font.weight: Font.Medium
                    font.pixelSize: panel.view.sheetBodyPx
                }
            }
        }
        Item {
            id: pane
            x: panel.splitSide + panel.pad
            y: panel.listTop
            width: parent.width - panel.pad - x - (panel.ccPreviewPage ? 296 : 0)
            height: panel.shown * panel.step - panel.splitGap

            Repeater {
                id: rowRepeater
                model: panel.rows.length
                delegate: Item {
                    id: rowItem
                    property var r: panel.rows[index] || ({})
                    property bool f: !panel.side && index === panel.index
                    property bool stepper: false
                    property bool chevron: r.kind === "home" || r.kind === "app" || r.kind === "choice"
                    property real ry: (index - panel.scroll) * panel.step
                    // rows sliding out of the list fade out; the rows at its edges dim while more lie beyond them
                    // (not the row in focus: with four rows or fewer on show it can be the one at an edge)
                    property real out: Math.max(-ry, ry + panel.splitRow - pane.height)
                    property real above: Math.max(0, Math.min(1, panel.scroll))
                    property real below: Math.max(0, Math.min(1, panel.rows.length - panel.shown - panel.scroll))
                    property real fromTop: Math.max(0, Math.min(1, ry / panel.step))
                    property real fromBottom: Math.max(0, Math.min(1, (pane.height - ry - panel.splitRow) / panel.step))
                    property real k: Math.max(0, 1 - Math.max(out, 0) / (panel.splitRow * 0.6)) * (f ? 1 : (1 - 0.55 * above * (1 - fromTop)) * (1 - 0.55 * below * (1 - fromBottom)))
                    property color labelColor: r.destructive ? (f ? panel.view.redOnWhite : panel.view.red) : f ? panel.view.ink : "white"
                    property real labelOpacity: (r.disabled ? 0.42 : 1) * (f ? 1 : panel.view.textStatic / 255)
                    // where what's on its right begins (a tick, the colours, its value and arrows): its name and the line
                    // under it end 24 px before that, as Home+'s (settings.c: row_room)
                    property real ends: checkMark.visible ? checkMark.x
                        : r.kind === "toggle" ? width - 36 - panel.switchW
                        : r.kind === "tint" ? width - 36 - panel.swatchD - (r.colours.length - 1) * panel.swatchPitch - 6
                        : backArrow.visible ? backArrow.x : value.visible ? value.x : forward.visible ? forward.x : width - 36

                    y: ry
                    width: pane.width
                    height: panel.splitRow
                    opacity: k
                    visible: k > 0

                    RectangularGlow { // focused, it lifts
                        visible: rowItem.f
                        x: 0; y: 8; width: parent.width; height: parent.height
                        glowRadius: 18; spread: 0.1; cornerRadius: 28 + glowRadius
                        color: "black"
                        opacity: 0.4
                    }
                    Rectangle { anchors.fill: parent; radius: 28; color: panel.view.white; visible: rowItem.f }
                    Rectangle { // hold OK progress bar on resizable Control Center rows
                        visible: rowItem.f && panel.rowCanHold && panel.holdRatio > 0.02
                        x: 28; y: parent.height - 5; height: 3; radius: 1.5
                        width: Math.max(0, (parent.width - 56) * panel.holdRatio)
                        color: "#0a84ff"
                    }
                    Rectangle { // not focused: dark under the glass, so its label reads over anything bright
                        anchors.fill: parent
                        radius: 28
                        color: Qt.rgba(12 / 255, 12 / 255, 16 / 255, 95 / 255)
                        visible: !rowItem.f
                        Rectangle { anchors.fill: parent; radius: 28; color: Qt.rgba(1, 1, 1, 18 / 255) }
                    }
                    Text {
                        id: label
                        x: 36
                        y: (rowItem.height - height - (rowItem.r.desc ? desc.height : 0)) / 2
                        width: Math.max(0, Math.min(600, rowItem.ends - 24 - x))
                        elide: Text.ElideRight
                        text: rowItem.r.label || ""
                        color: rowItem.labelColor
                        opacity: rowItem.labelOpacity
                        font.family: panel.view.fontMedium
                        font.weight: Font.Medium
                        font.pixelSize: panel.view.sheetButtonPx
                    }
                    Text {
                        id: desc
                        x: 36
                        y: label.y + label.height
                        width: Math.max(0, Math.min(760, rowItem.ends - 24 - x))
                        elide: Text.ElideRight
                        visible: !!rowItem.r.desc
                        text: rowItem.r.desc || ""
                        color: rowItem.f ? "#58585e" : "white"
                        opacity: rowItem.f ? 1 : panel.view.textSecondary / 255
                        font.family: panel.view.fontMedium
                        font.weight: Font.Medium
                        font.pixelSize: panel.splitDescPx
                    }
                    Rectangle { // pill toggle switch on the right
                        id: toggleSwitch
                        visible: rowItem.r.kind === "toggle"
                        anchors.right: parent.right
                        anchors.rightMargin: 36
                        anchors.verticalCenter: parent.verticalCenter
                        width: panel.switchW
                        height: panel.switchH
                        radius: height / 2
                        color: rowItem.r.on ? "#34c759" : (rowItem.f ? "#c2c2ca" : Qt.rgba(120 / 255, 120 / 255, 128 / 255, 125 / 255))
                        border.width: !rowItem.r.on && !rowItem.f ? 1 : 0
                        border.color: Qt.rgba(1, 1, 1, 36 / 255)
                        Behavior on color { enabled: !panel.view.still; ColorAnimation { duration: 110 } }
                        Rectangle {
                            width: panel.switchD
                            height: width
                            radius: width / 2
                            anchors.verticalCenter: parent.verticalCenter
                            x: rowItem.r.on ? parent.width - width - (parent.height - height) / 2 : (parent.height - height) / 2
                            color: "white"
                            Behavior on x { enabled: !panel.view.still; NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                        }
                    }
                    Text { // the choice that's on: a tick, in its label's colour
                        id: checkMark
                        visible: !!rowItem.r.on && rowItem.r.kind === "check"
                        anchors.right: parent.right
                        anchors.rightMargin: 36
                        anchors.verticalCenter: parent.verticalCenter
                        text: "✓"
                        color: rowItem.labelColor
                        opacity: rowItem.labelOpacity
                        font.family: panel.view.fontMedium
                        font.weight: Font.Medium
                        font.pixelSize: panel.view.sheetButtonPx
                    }
                    Repeater { // the colours, the one that's on ringed in the label's colour
                        model: rowItem.r.kind === "tint" ? rowItem.r.colours.length : 0
                        delegate: Rectangle {
                            x: rowItem.width - 36 - panel.swatchD - (rowItem.r.colours.length - 1 - index) * panel.swatchPitch
                            anchors.verticalCenter: parent.verticalCenter
                            width: panel.swatchD
                            height: width
                            radius: width / 2
                            color: rowItem.r.colours[index]
                            Rectangle {
                                visible: index === rowItem.r.on
                                anchors.centerIn: parent
                                width: parent.width + 12
                                height: width
                                radius: width / 2
                                color: "transparent"
                                border.width: 2.5
                                border.color: rowItem.labelColor
                            }
                        }
                    }
                    Text { // ‹ value ›: Left and Right change it; › alone: OK goes somewhere
                        id: forward
                        visible: rowItem.stepper || rowItem.chevron
                        anchors.right: parent.right
                        anchors.rightMargin: 36
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: -2
                        text: "›"
                        color: rowItem.f ? "#78787e" : "white"
                        opacity: rowItem.f ? 1 : panel.view.textTertiary / 255
                        font.family: panel.view.fontSemi
                        font.weight: Font.DemiBold
                        font.pixelSize: 34
                    }
                    Text {
                        id: value
                        visible: !!rowItem.r.value
                        anchors.right: forward.visible ? forward.left : parent.right
                        anchors.rightMargin: rowItem.stepper ? 16 : rowItem.chevron ? 14 : 36
                        anchors.verticalCenter: parent.verticalCenter
                        text: rowItem.r.value || ""
                        color: rowItem.f ? "#58585e" : "white"
                        opacity: rowItem.f ? 1 : panel.view.textTertiary / 255
                        font.family: panel.view.fontMedium
                        font.weight: Font.Medium
                        font.pixelSize: panel.view.sheetButtonPx
                    }
                    Text {
                        id: backArrow
                        visible: rowItem.stepper
                        anchors.right: value.left
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: -2
                        text: "‹"
                        color: forward.color
                        opacity: forward.opacity
                        font: forward.font
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: rowItem.k > 0.4 && !panel.view.sheet && !panel.view.closing
                        onPositionChanged: {
                            if (!panel.view.pointerMoved(parent, mouse.x, mouse.y)) return;
                            panel.side = false;
                            panel.index = index;
                        }
                        onClicked: { panel.side = false; panel.index = index; panel.view.ok(); }
                    }
                }
            }
        }
        Rectangle { // miniature live Control Center preview on Settings -> Control Center
            visible: panel.ccPreviewPage
            x: box.width - panel.pad - width
            y: panel.listTop
            width: 268
            height: Math.min(pane.height, 26 + 44 + (panel.ccPreviewLayout.rows || 1) * (46 + 8) + 28)
            radius: 26
            color: Qt.rgba(12 / 255, 12 / 255, 16 / 255, 0.55)
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.14)
            Text {
                x: 20; y: 18
                text: panel.view.tr("Preview")
                color: "white"
                opacity: panel.view.textSecondary / 255
                font.family: panel.view.fontSemi; font.weight: Font.DemiBold; font.pixelSize: 20
            }
            Item {
                x: 22; y: 56
                width: 4 * 46 + 3 * 12; height: parent.height - 72
                Repeater {
                    model: panel.ccPreviewLayout.items
                    delegate: Rectangle {
                        x: modelData.col * 58
                        y: modelData.row * 54
                        width: modelData.w * 46 + (modelData.w - 1) * 12
                        height: modelData.h * 46 + (modelData.h - 1) * 8
                        radius: (modelData.w === 2 && modelData.h === 2) ? 14 : Math.min(width, height) / 2
                        color: modelData.hl ? panel.view.white : modelData.active ? Qt.rgba(52 / 255, 199 / 255, 89 / 255, 0.35) : Qt.rgba(1, 1, 1, 0.14)
                        border.width: panel.ccPreviewLayout.over && modelData.hl ? 2 : 0
                        border.color: "#ff453a"
                        Image {
                            id: prevGlyph
                            anchors.centerIn: parent
                            width: 22; height: 22
                            source: "glyphs/" + modelData.icon + ".png"
                            smooth: true; mipmap: true; visible: false
                        }
                        Tint {
                            anchors.fill: prevGlyph
                            src: prevGlyph
                            color: modelData.hl ? panel.view.ink : "white"
                        }
                    }
                }
            }
        }
        Text {
            visible: panel.problem !== ""
            x: pane.x
            y: parent.height - panel.pad - height
            text: panel.problem
            color: "white"
            opacity: panel.view.textStatic / 255
            font.family: panel.view.fontMedium
            font.weight: Font.Medium
            font.pixelSize: panel.splitHintPx
        }
        Row { // RDR2-style bottom-right keycap prompts inside the Settings corner (sheet.c: draw_split)
            anchors.right: parent.right
            anchors.rightMargin: panel.pad
            anchors.bottom: parent.bottom
            anchors.bottomMargin: panel.pad
            spacing: 12
            Repeater {
                model: panel.side
                    ? [{ key: "back", label: panel.view.tr("Close"), hold: false }, { key: "ok", label: panel.view.tr("Open"), hold: false }]
                    : (panel.rowCanHold
                        ? [{ key: "back", label: panel.view.tr("Back"), hold: false }, { key: "ok", label: panel.view.tr("Resize"), hold: true }, { key: "ok", label: panel.view.tr("Select"), hold: false }]
                        : [{ key: "back", label: panel.view.tr("Back"), hold: false }, { key: "ok", label: panel.view.tr("Select"), hold: false }])
                delegate: Rectangle {
                    readonly property bool isHold: !!modelData.hold
                    readonly property real slotW: isHold ? 40 : (modelData.key === "back" ? 34 : Math.max(34, okKeyTxt.implicitWidth + 16))
                    readonly property real padL: isHold ? 7 : 8
                    width: padL + slotW + 10 + actTxt.implicitWidth + 16
                    height: 44
                    radius: height / 2
                    color: Qt.rgba(16 / 255, 18 / 255, 26 / 255, 165 / 255)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 38 / 255)
                    Rectangle { // hold ring track + dynamic cyan progress
                        visible: isHold
                        x: padL + (slotW - 39) / 2; anchors.verticalCenter: parent.verticalCenter
                        width: 39; height: 39; radius: 19.5
                        color: "transparent"
                        border.width: 2.6
                        border.color: isHold && panel.holdRatio > 0.02 ? "#10e8f4" : Qt.rgba(1, 1, 1, 90 / 255)
                    }
                    Rectangle {
                        x: padL + (slotW - (isHold ? 30 : slotW)) / 2
                        anchors.verticalCenter: parent.verticalCenter
                        width: isHold ? 30 : slotW
                        height: isHold ? 30 : 26
                        radius: isHold ? 15 : 9
                        color: Qt.rgba(240 / 255, 242 / 255, 246 / 255, 232 / 255)
                        Text {
                            id: okKeyTxt
                            visible: modelData.key === "ok"
                            anchors.centerIn: parent
                            text: panel.view.tr("OK")
                            color: "#16181e"
                            font.family: panel.view.fontBold
                            font.weight: Font.Bold
                            font.pixelSize: isHold ? 13 : 16
                        }
                        Image {
                            id: backKeyImg
                            visible: false
                            anchors.centerIn: parent
                            width: 22; height: 22
                            source: "glyphs/rem-back.png"
                            smooth: true; mipmap: true
                        }
                        Tint {
                            anchors.fill: backKeyImg
                            visible: modelData.key === "back"
                            src: backKeyImg
                            color: "#16181e"
                        }
                    }
                    Rectangle {
                        visible: isHold
                        x: padL + slotW - 14; y: 4; width: 18; height: 18; radius: 9
                        color: Qt.rgba(16 / 255, 18 / 255, 26 / 255, 245 / 255)
                        Image { id: clockKeyImg; anchors.centerIn: parent; width: 16; height: 16; source: "glyphs/mini-clock.png"; visible: false; smooth: true; mipmap: true }
                        Tint { anchors.fill: clockKeyImg; src: clockKeyImg; color: panel.holdRatio > 0.02 ? "#10e8f4" : "white" }
                    }
                    Text {
                        id: actTxt
                        x: padL + slotW + 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        color: Qt.rgba(240 / 255, 242 / 255, 246 / 255, 220 / 255)
                        font.family: panel.view.fontMedium
                        font.weight: Font.Medium
                        font.pixelSize: 21
                    }
                }
            }
        }
        Rectangle {
            visible: panel.choiceOpen
            anchors.fill: parent
            radius: panel.rad
            color: Qt.rgba(10 / 255, 10 / 255, 14 / 255, 0.72)
            MouseArea { anchors.fill: parent; onClicked: panel.choiceOpen = false }
            Rectangle {
                width: panel.ccPreviewChoice ? 960 : 640
                height: Math.min(panel.height - 80, Math.max(panel.ccPreviewChoice ? 420 : 0, 96 + (panel.choiceOptions.length + 1) * 76))
                anchors.centerIn: parent
                radius: 34
                color: Qt.rgba(28 / 255, 30 / 255, 38 / 255, 0.96)
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.16)
                Text {
                    x: 32; y: 26
                    text: panel.choiceRow ? (panel.choiceRow.label || "") : ""
                    color: "white"
                    font.family: panel.view.fontSemi; font.weight: Font.DemiBold; font.pixelSize: 28
                }
                Column {
                    x: 24; y: 80; width: panel.ccPreviewChoice ? 592 : parent.width - 48; spacing: 8
                    Repeater {
                        model: panel.choiceOptions.length
                        delegate: Rectangle {
                            property bool f: index === panel.choiceIndex
                            property var opt: panel.choiceOptions[index] || ({})
                            property bool on: panel.choiceRow && opt.label === panel.choiceRow.value
                            width: parent.width; height: 68; radius: 20
                            color: f ? panel.view.white : Qt.rgba(1, 1, 1, 0.07)
                            opacity: opt.disabled ? 0.42 : 1
                            Text {
                                x: 24; anchors.verticalCenter: parent.verticalCenter
                                text: opt.label || ""
                                color: f ? panel.view.ink : "white"
                                font.family: panel.view.fontMedium; font.weight: Font.Medium; font.pixelSize: 26
                            }
                            Text {
                                visible: on
                                anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter
                                text: "✓"
                                color: f ? panel.view.ink : "white"
                                font.family: panel.view.fontSemi; font.pixelSize: 26
                            }
                            MouseArea {
                                anchors.fill: parent; hoverEnabled: true
                                onEntered: panel.choiceIndex = index
                                onClicked: { panel.choiceIndex = index; panel.ok(); }
                            }
                        }
                    }
                }
                Rectangle {
                    visible: panel.ccPreviewChoice
                    x: parent.width - width - 28; y: 80
                    width: 288; height: parent.height - 104; radius: 24
                    color: Qt.rgba(12 / 255, 12 / 255, 16 / 255, 0.72)
                    border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.14)
                    Text {
                        x: 20; y: 16
                        text: panel.view.tr("Preview")
                        color: "white"; opacity: panel.view.textSecondary / 255
                        font.family: panel.view.fontSemi; font.weight: Font.DemiBold; font.pixelSize: 20
                    }
                    Item {
                        x: 32; y: 52
                        width: 4 * 46 + 3 * 12; height: parent.height - 64
                        Repeater {
                            model: panel.ccPreviewLayout.items
                            delegate: Rectangle {
                                x: modelData.col * 58
                                y: modelData.row * 54
                                width: modelData.w * 46 + (modelData.w - 1) * 12
                                height: modelData.h * 46 + (modelData.h - 1) * 8
                                radius: (modelData.w === 2 && modelData.h === 2) ? 14 : Math.min(width, height) / 2
                                color: modelData.hl ? panel.view.white : modelData.active ? Qt.rgba(52 / 255, 199 / 255, 89 / 255, 0.35) : Qt.rgba(1, 1, 1, 0.14)
                                border.width: panel.ccPreviewLayout.over && modelData.hl ? 2 : 0
                                border.color: "#ff453a"
                                Image {
                                    id: chPrevGlyph
                                    anchors.centerIn: parent
                                    width: 22; height: 22
                                    source: "glyphs/" + modelData.icon + ".png"
                                    smooth: true; mipmap: true; visible: false
                                }
                                Tint {
                                    anchors.fill: chPrevGlyph
                                    src: chPrevGlyph
                                    color: modelData.hl ? panel.view.ink : "white"
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
