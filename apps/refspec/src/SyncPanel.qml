pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Controls
import "Commands.js" as Commands

Controls.Popup {
    id: panel
    required property var host
    required property var browser
    readonly property var work: browser.workspace
    property string action: ""
    property string origin: ""
    property var dataSet: ({})
    property string source: ""
    property string remote: ""
    property string destination: ""
    property bool creating: false
    property bool submitted: false
    property string failure: ""
    readonly property bool fetch: action==="fetch"
    readonly property bool pull: action==="pull"
    readonly property bool push: action==="push"
    readonly property bool revision: action==="pushRevision"
    readonly property bool tag: action==="pushTag"
    readonly property bool into: action==="fetchInto"
    readonly property string caption: revision ? "Push revision" : tag ? "Push tag" : into ? "Fetch into branch" : Commands.label(action)
    readonly property var target: dataSet.target || {}
    readonly property var remotes: dataSet.remotes || []
    readonly property var local: (dataSet.locals || []).find(b=>b.name===source)
    readonly property var branches: (dataSet.tracking || []).filter(b=>b.remote===remote)
    readonly property var tip: branches.find(b=>b.name===destination)
    readonly property bool upstream: !!local && local.remote===remote && local.upstream===destination
    readonly property bool all: (fetch || tag) && !target.remote && remotes.length>1 && allRemotes.checked
    readonly property bool running: submitted && work.writing
    readonly property bool forceSelected: (fetch || ((push || revision) && !creating && !!tip)) && force.checked
    readonly property bool skipHook: push && noVerify.checked
    readonly property var destinations: tag ? remotes : dataSet.eligible || []
    readonly property string route: {
        if (!remote) return "Add a remote to continue."
        const direction=action.startsWith("push") ? "TO   " : "FROM   "
        if (all) return direction+destinations.length+(destinations.length===1 ? " remote" : " remotes")
        const branch=tag ? target.tag : destination
        return direction+remote+(!fetch && branch ? "/"+branch : "")
    }
    // Use only the endpoints already sanitized for this action by readNetwork.
    readonly property var endpoints: {
        const result=new Map()
        for (const entry of dataSet.addresses || []) {
            const split=entry.indexOf("\t")
            if (split<1) continue
            const name=entry.slice(0,split)
            if (!result.has(name)) result.set(name,[])
            result.get(name).push(entry.slice(split+1))
        }
        return result
    }
    readonly property var addresses: endpoints.get(remote) || []
    function report() {
        if (failure) return failure
        const lines=[route]
        if (all) {
            for (const name of remotes) {
                if (!destinations.includes(name)) {
                    lines.push(name+"    (excluded)")
                    continue
                }
                const urls=endpoints.get(name)
                if (urls) for (const url of urls) lines.push(name+"    "+url)
                else lines.push(name)
            }
        } else lines.push(...addresses)
        if (display.warning) lines.push(display.warning)
        return lines.join("\n")
    }
    readonly property string caution: {
        if (forceSelected && fetch) return "May replace local refs and tags"
        if (forceSelected) return (skipHook ? "Skip hook · replace at " : "Replace only at ")+(tip?.id || "").slice(0,12)
        if (skipHook) return "Bypass the pre-push hook"
        if (tag && all) return "Publish tag to all remotes"
        return ""
    }
    readonly property bool choosing: fromLocal.choosing || via.choosing || toBranch.choosing ||
                                     method.choosing || changes.choosing
    readonly property string problem: {
        if (!remotes.length) return "No remotes configured."
        if (tag) return target.tag && target.id && (all || remotes.includes(remote)) ? "" : "Select a tag and destination."
        if (all) return dataSet.eligible?.length ? "" : "Git excludes every remote from Fetch All."
        if (!remotes.includes(remote)) return "Select a remote."
        if (fetch) return ""
        if (into && local?.checkedOut) return "This branch is checked out in a worktree."
        if (into && local?.id!==target.id) return "The branch moved. Refresh and review the destination."
        if (!revision && !local) return pull ? "Check out a branch with a commit first." : "Select a local branch."
        if (target.source && target.id!==local.id) return "The local branch moved. Refresh before pushing."
        if (pull && target.branch && target.id!==tip?.id) return "The selected branch moved. Refresh before pulling."
        if (creating) {
            if (!destination || destination.startsWith("-") || /\s/.test(destination)) return "Enter a valid branch name."
            return tip ? "This branch already exists. Select it from the list." : ""
        }
        if (!tip) return branches.length ? "Select a remote branch." : "Fetch this remote to list its branches."
        return ""
    }
    parent: Controls.Overlay.overlay
    x: Math.round((parent.width-width)/2)
    width: Math.min(540,host.width-48)
    // Reserve room below the controls even before an error arrives. Only the
    // form scrolls on short windows. Opening the report never moves a key.
    readonly property int available: host.height-y-39
    readonly property int mainHeight: Math.min(available-96,form.implicitHeight+footer.height+heading.height+2*padding+10+footer.gap)
    readonly property int dockHeight: details.checked ? Math.min(156,available-mainHeight) : 0
    height: mainHeight+dockHeight
    modal: true; dim: false; padding: 17; focus: true
    onAboutToShow: host.hints.owner=null
    closePolicy: running ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnPressOutside |
                 (details.checked ? 0 : Controls.Popup.CloseOnEscape)
    background: Item {
        PopupFrame {
            visible: details.checked; lifted: true
            width: parent.width; y: panel.mainHeight-7; height: panel.dockHeight+7
        }
        PopupFrame { lifted: true; width: parent.width; height: panel.mainHeight }
    }
    function selectRemote(name) {
        remote=name
        const preferred=push && local?.pushRemote===remote ? local.publish :
                        local?.remote===remote ? local.upstream : ""
        destination=target.branch || preferred || (branches.some(b=>b.name===source) ? source : "")
        creating=push && !tip && !!source
        if (creating && !destination) destination=source
        if (pull && !tip && !target.branch) destination=""
        newBranch.text=destination
        resetTargetOptions()
    }
    function resetTargetOptions() {
        track.checked=!local?.upstream
        force.checked=false
        noVerify.checked=false
        allTags.checked=false
    }
    function selectSource(name) {
        source=name
        const preferred=push ? local?.pushRemote : ""
        selectRemote(target.remote || [preferred,local?.remote,"origin"].find(n=>remotes.includes(n)) || remotes[0] || "")
    }
    function present(verb,context) {
        origin=work.root
        submitted=false
        action=verb
        dataSet=Object.assign({},context)
        failure=""
        details.checked=false
        scroll.contentY=0
        const prefs=dataSet.defaults || {}
        const head=browser.headBranch
        selectSource(target.into || target.source || head || "")
        const fetchDefault=fetch ? work.prefs.fetchRemote || "" : ""
        if (fetch || tag) selectRemote(target.remote || [fetchDefault,browser.upstream ? remotes.slice().sort((a,b)=>b.length-a.length)
            .find(r=>browser.upstream.startsWith(r+"/")) : "", "origin"].find(n=>remotes.includes(n)) || remotes[0] || "")
        allRemotes.checked=fetch && !!prefs.allRemotes && !target.remote && remotes.length>1
        noTags.checked=!!prefs.noTags
        checkModules.checked=true
        method.value=Commands.pullName(prefs.method) || method.options[0]
        changes.value=changes.options[0]
        // A shortcut may repeat a resolved transfer. Creating a ref, choosing
        // among ambiguous destinations or handling local edits needs the form.
        const known=fetch ? (all || (fetchDefault ? remotes.includes(fetchDefault) :
                            remotes.length===1 || !!browser.tracking)) :
                    pull ? upstream :
                    push && !!local?.publish && local.pushRemote===remote && local.publish===destination
        if (target.direct && known && !problem && !creating && !(pull && dataSet.dirty)) submit(false)
        else open()
    }
    function submit(remember) {
        if (problem || failure || work.writing || work.root!==origin) return
        details.checked=false
        submitted=true
        work.run(action,{
            value:remote, extra:destination, source:source, rememberChoices:remember && (fetch || push || pull),
            allRemotes:all, noTags:fetch && noTags.checked, force:forceSelected,
            method:Commands.pullId(method.value),
            changes:["keep","reapply","stash"][changes.options.indexOf(changes.value)],
            option:push && !upstream && track.checked, createBranch:push && creating,
            checkModules:push && !!dataSet.modules && checkModules.checked,
            allTags:push && allTags.checked, noVerify:skipHook
        })
    }
    Connections {
        target: panel.work
        function onCompleted(verb,ok) {
            if (!panel.visible || panel.action!==verb) return
            if (ok || !panel.submitted) panel.close()
            else panel.failure=panel.work.error
        }
        function onSectionChanged() {
            if (panel.visible && panel.work.root!==panel.origin) panel.close()
        }
    }
    Shortcut {
        sequence: "Escape"; autoRepeat: false
        enabled: panel.visible && details.checked && !panel.choosing
        onActivated: { details.checked=false; details.forceActiveFocus(Qt.TabFocusReason) }
    }
    Shortcut {
        sequences: ["Return","Enter"]; autoRepeat: false
        enabled: panel.visible && !panel.choosing && !panel.running && !panel.failure && !details.checked
        onActivated: {
            if (details.activeFocus) details.click()
            else if (dismiss.activeFocus) dismiss.click()
            else panel.submit(true)
        }
    }

    component Caption: Label {
        Layout.preferredWidth: 116; color: "#bdc7d1"; font.weight: Font.Bold
    }
    component Choice: ChoiceKey {
        Layout.fillWidth: true; Layout.preferredHeight: 34
        fullWidth: true; menuWidth: width
        hint: value || placeholder
    }
    component Check: Rocker {
        Layout.fillWidth: true; Layout.preferredHeight: 29
    }
    contentItem: Item {
        RowLayout {
            id: heading
            objectName: "sheet-"+panel.action
            width: parent.width; height: 35
            Legend { text: panel.caption }
            Item { Layout.fillWidth: true }
            Readout {
                id: reference
                visible: !!where.text
                Layout.preferredHeight: 25; Layout.preferredWidth: Math.min(200,where.implicitWidth+22)
                Label {
                    id: where
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    elide: Text.ElideMiddle
                    text: (panel.pull || panel.push) && panel.upstream && panel.source===panel.browser.headBranch ?
                          panel.browser.divergence : (panel.target.id || panel.local?.id || panel.browser.head || "").slice(0,10)
                    color: reference.ink; mono: true; font.pixelSize: 12
                }
            }
        }
        Rectangle { width: parent.width; y: heading.height; height: 1; color: "#40464d" }
        Flickable {
            id: scroll
            objectName: "transferForm"
            anchors { top: heading.bottom; topMargin: 10; bottom: footer.top; bottomMargin: footer.gap; left: parent.left; right: parent.right }
            clip: true; boundsBehavior: Flickable.StopAtBounds; contentHeight: form.implicitHeight
            // Switching transfers can give a control focus before the grid
            // has laid out the new rows. Recheck once the new size settles.
            function revealFocus() {
                if (!panel.visible || contentHeight<=height) return
                const item=panel.host.activeFocusItem
                for (let p=item; p; p=p.parent) {
                    if (p!==form) continue
                    const top=item.mapToItem(form,0,0).y
                    if (top<contentY) contentY=top
                    else if (top+item.height>contentY+height) contentY=top+item.height-height
                    break
                }
            }
            onContentHeightChanged: Qt.callLater(revealFocus)
            onHeightChanged: Qt.callLater(revealFocus)
            Connections {
                target: panel.host
                enabled: panel.visible
                function onActiveFocusItemChanged() { scroll.revealFocus() }
            }
            ColumnLayout {
                id: form
                width: syncRail.rowWidth-(syncRail.travel>0 ? 4 : 0); spacing: 6
                GridLayout {
                    visible: !!panel.remotes.length
                    enabled: !panel.running && !panel.failure
                    Layout.fillWidth: true; columns: 2; rowSpacing: 6; columnSpacing: 10
                    Caption { visible: panel.tag || panel.into || panel.revision; text: panel.tag ? "Tag" : panel.into ? "Into" : "Commit" }
                    Label {
                        objectName: "syncObject"; visible: panel.tag || panel.into || panel.revision
                        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#93dabe"
                        text: (panel.tag ? panel.target.tag+"   " : panel.into ? panel.target.into+"   " : "")+
                              (panel.target.id || "")+(panel.into ? "\nFast-forward only" : "")
                    }
                    Caption { visible: panel.push; text: "Local branch" }
                    Choice {
                        id: fromLocal
                        objectName: "syncSource"; visible: panel.push
                        value: panel.source; options: (panel.dataSet.locals || []).map(b=>b.name)
                        enabled: !panel.target.source && options.length>0
                        onChosen: name=>panel.selectSource(name)
                    }
                    Caption { text: "Remote" }
                    Choice {
                        id: via
                        objectName: "choice-value"
                        options: panel.remotes
                        value: panel.all ? "All eligible remotes" : panel.remote
                        enabled: options.length>1 && !panel.target.remote && !panel.all
                        onChosen: name=>panel.selectRemote(name)
                    }
                    Caption { visible: !panel.fetch && !panel.tag; text: panel.pull || panel.into ? "From branch" : panel.creating ? "New branch" : "To branch" }
                    RowLayout {
                        visible: !panel.fetch && !panel.tag; Layout.fillWidth: true
                        Choice {
                            id: toBranch
                            objectName: "syncDestination"
                            visible: !panel.creating
                            enabled: !panel.target.branch && options.length>0
                            value: panel.destination
                            options: panel.branches.map(b=>b.name)
                            placeholder: options.length ? "Choose a branch" : "No fetched branches"
                            onChosen: name=>{ panel.destination=name; panel.resetTargetOptions() }
                        }
                        Field {
                            id: newBranch
                            objectName: "newRemoteBranch"; visible: panel.creating
                            Layout.fillWidth: true; Layout.preferredHeight: 34; search: false
                            placeholderText: "Branch name"
                            onTextEdited: panel.destination=text
                        }
                        Key {
                            objectName: "newBranchMode"
                            visible: panel.push
                            symbol: panel.creating ? "close" : "plus"
                            hint: panel.creating ? "Select an existing branch" : "Push to a new branch"
                            onClicked: {
                                panel.creating=!panel.creating
                                panel.destination=""
                                newBranch.clear()
                                panel.resetTargetOptions()
                                if (panel.creating) newBranch.forceActiveFocus()
                            }
                        }
                    }
                    Caption { visible: panel.pull; text: "Into" }
                    Label {
                        Layout.fillWidth: true; visible: panel.pull; color: "#93dabe"
                        text: panel.source || "Detached HEAD"; elide: Text.ElideMiddle
                    }
                    Caption { visible: panel.pull; text: "Integrate" }
                    Choice {
                        id: method
                        objectName: "syncMethod"; visible: panel.pull
                        options: Commands.pullChoices(); value: options[0]
                        onChosen: name=>value=name
                    }
                    Caption { visible: changes.visible; text: "Local changes" }
                    Choice {
                        id: changes
                        objectName: "syncChanges"; visible: panel.pull && !!panel.dataSet.dirty
                        options: ["Keep in place","Stash and reapply","Leave in stash"]; value: "Keep in place"
                        onChosen: name=>value=name
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2; rowSpacing: 3; columnSpacing: 12
                    visible: !!panel.remotes.length && !panel.pull && !panel.into &&
                             (!panel.tag || (panel.remotes.length>1 && !panel.target.remote))
                    enabled: !panel.running && !panel.failure
                    Check {
                        id: allRemotes
                        objectName: "toggle-allRemotes"; text: "All remotes"
                        visible: (panel.tag || panel.fetch) && panel.remotes.length>1 && !panel.target.remote
                    }
                    Check { id: noTags; objectName: "toggle-noTags"; visible: panel.fetch; text: "Skip tags" }
                    Check {
                        id: track
                        objectName: "toggle-tracking"; visible: panel.push && !!panel.local && !panel.upstream
                        text: "Set as upstream"
                    }
                    Check {
                        id: checkModules
                        objectName: "toggle-checkModules"; visible: panel.push && !!panel.dataSet.modules
                        text: "Check submodules"
                    }
                    Check { id: allTags; objectName: "toggle-allTags"; visible: panel.push; text: "Push all tags" }
                    Check { id: noVerify; objectName: "toggle-noVerify"; visible: panel.push; text: "Skip pre-push hook"; caution: true }
                    Check {
                        id: force
                        objectName: "toggle-force"; visible: panel.fetch || ((panel.push || panel.revision) && !panel.creating && !!panel.tip)
                        text: panel.fetch ? "Force ref updates" : "Force with lease"
                        caution: true
                    }
                }
            }
        }
        Rail { id: syncRail; view: scroll }
        Rectangle { visible: footer.gap>0; y: footer.y-12; width: parent.width; height: 1; color: "#44494f" }
        ColumnLayout {
            id: footer
            readonly property int gap: panel.remotes.length ? 22 : 0
            y: panel.mainHeight-2*panel.padding-height
            width: parent.width; spacing: 9
            // Reserve both changing legends before the form appears.
            FontMetrics { id: lettering; font: confirm.legendFont }
            function keyWidth(...labels) {
                return Math.ceil(Math.max(...labels.map(label=>lettering.advanceWidth(label))))+32
            }
            TransferDisplay {
                id: display
                objectName: "transferDisplay"
                Layout.fillWidth: true
                route: panel.route
                address: panel.all ? panel.destinations.join("  ·  ") : panel.addresses.join("  ·  ")
                progress: panel.running ? panel.work.transfer : ""
                warning: panel.problem || panel.caution
                failure: panel.failure
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Key {
                    id: details
                    objectName: "transferDetails"
                    Layout.preferredWidth: 88; Layout.preferredHeight: 40
                    text: "Details"; checkable: true
                    enabled: !panel.running && (!!panel.failure || panel.all || panel.addresses.length>1 ||
                             !!panel.caution || display.clipped)
                    onEnabledChanged: if (!enabled) checked=false
                }
                Item { Layout.fillWidth: true }
                Key {
                    id: confirm
                    objectName: "confirmCommand"
                    Layout.preferredHeight: 40
                    legendLight: panel.failure ? Readout.Amber : kind===Key.Danger ? Readout.Red : Readout.Mint
                    Layout.preferredWidth: footer.keyWidth(panel.caption,"Review again","Add remote")
                    kind: panel.failure || !panel.remotes.length ? Key.Utility :
                          panel.forceSelected || panel.skipHook || (panel.tag && panel.all) ? Key.Danger : Key.Primary
                    enabled: !panel.work.writing && (!panel.remotes.length || !panel.problem)
                    text: !panel.remotes.length ? "Add remote" : panel.failure ? "Review again" : panel.caption
                    onClicked: {
                        if (!panel.remotes.length) { panel.close(); panel.host.command("remote") }
                        else if (!panel.failure) panel.submit(true)
                        else { panel.close(); panel.work.prepare(panel.action,Object.assign({},panel.target,{direct:false})) }
                    }
                }
                Key {
                    id: dismiss
                    objectName: "syncCancel"
                    Layout.preferredHeight: 40
                    legendLight: panel.running ? Readout.Red : Readout.White
                    Layout.preferredWidth: footer.keyWidth("Cancel","Stop","Close")
                    enabled: !panel.running || panel.work.transfer!=="Stopping…"
                    text: panel.running ? "Stop" : panel.failure || !panel.remotes.length ? "Close" : "Cancel"
                    onClicked: { if (panel.running) panel.work.stopTransfer(); else panel.close() }
                }
            }
        }
        Loader {
            y: panel.mainHeight-4; width: parent.width
            height: Math.max(0,panel.dockHeight-2*panel.padding+4)
            active: details.checked
            sourceComponent: Editor {
                objectName: "transferReport"
                readOnly: true; mono: true; text: panel.report()
            }
        }
    }
}
