pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io
import qs.Common
import qs.Services
import qs.DCommon.Widgets
import qs.Modules.Plugins

// Control Center editable widget (no standalone bar pill).
PluginComponent {
    id: root

    property string currentProfile: "game"
    property string currentOrientation: "landscape"
    property string currentPost: "off"
    property bool available: false
    property string actionError: ""

    readonly property var profiles: [
        { id: "dynamic", name: "动态", icon: "auto_awesome", hint: "动态均衡" },
        { id: "movie", name: "电影", icon: "movie", hint: "对白增强" },
        { id: "music", name: "音乐", icon: "music_note", hint: "音乐" },
        { id: "game", name: "游戏", icon: "sports_esports", hint: "游戏调音" },
        { id: "loud", name: "高响度", icon: "volume_up", hint: "高响度目标" }
    ]

    readonly property string statusScript: Qt.resolvedUrl("dolby-status.sh").toString().replace("file://", "")

    function profileInfo(id) {
        for (var i = 0; i < profiles.length; i++) {
            if (profiles[i].id === id)
                return profiles[i];
        }
        return profiles[0];
    }

    readonly property string profileLabel: profileInfo(currentProfile).name + "·" + (currentOrientation === "portrait" ? "竖" : "横")

    function refresh() {
        Proc.runCommand("y900Dolby.status", ["/bin/sh", statusScript], function(out, code) {
            if (code !== 0) {
                root.available = false;
                return;
            }
            var parts = (out || "").trim().split("|");
            if (parts.length < 4)
                return;
            root.currentProfile = parts[0] || "game";
            root.currentOrientation = parts[1] || "landscape";
            root.currentPost = parts[2] || "off";
            root.available = parts[3] === "1";
        }, 0, 5000, root);
    }

    function switchProfile(id) {
        root.actionError = "";
        Proc.runCommand("y900Dolby.switch", ["/usr/bin/y900-dolby-switch", id], function(out, code) {
            if (code !== 0) {
                root.actionError = (out || "").trim() || "场景切换失败";
                root.refresh();
                return;
            }
            root.currentProfile = id;
            root.refresh();
        }, 0, 5000, root);
    }

    function switchOrientation(orient) {
        root.actionError = "";
        Proc.runCommand("y900Dolby.orient", ["/usr/bin/y900-dolby-switch", orient], function(out, code) {
            if (code !== 0) {
                root.actionError = (out || "").trim() || "方向切换失败";
                root.refresh();
                return;
            }
            root.currentOrientation = orient;
            root.refresh();
        }, 0, 5000, root);
    }

    function togglePost() {
        var target = root.currentPost === "loud" ? "off" : "loud";
        root.actionError = "";
        root.currentPost = target;
        Proc.runCommand("y900Dolby.post", ["/usr/bin/y900-dolby-post", target], function(out, code) {
            if (code !== 0) {
                root.actionError = (out || "").trim() || "后级切换失败";
                root.refresh();
                return;
            }
            postRefresh1.restart();
            postRefresh2.restart();
        }, 0, 10000, root);
    }

    Timer {
        interval: 2500
        running: true
        repeat: true
        onTriggered: root.refresh()
    }

    Timer {
        id: postRefresh1
        interval: 1600
        repeat: false
        onTriggered: root.refresh()
    }

    Timer {
        id: postRefresh2
        interval: 3200
        repeat: false
        onTriggered: root.refresh()
    }

    Component.onCompleted: refresh()

    // Control Center tile properties
    ccWidgetIcon: root.available ? root.profileInfo(root.currentProfile).icon : "volume_off"
    ccWidgetPrimaryText: "Dolby 音效"
    ccWidgetSecondaryText: root.available ? root.profileLabel + (root.currentPost === "loud" ? " · 后级开" : " · 后级关") : "不可用"
    ccWidgetIsActive: root.available && (root.currentProfile === "loud" || root.currentPost === "loud")
    ccWidgetIsToggle: false

    onCcWidgetExpanded: root.refresh()

    component ChoiceButton: StyledRect {
        id: choice
        required property string label
        required property string icon
        required property bool isCurrent
        signal clicked()

        height: 36
        radius: Theme.cornerRadius
        color: choice.isCurrent ? Theme.primaryContainer : (choiceMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh)

        Row {
            anchors.centerIn: parent
            spacing: Theme.spacingXS

            DIcon {
                name: choice.icon
                color: choice.isCurrent ? Theme.primary : Theme.surfaceText
                anchors.verticalCenter: parent.verticalCenter
            }

            StyledText {
                text: choice.label
                color: Theme.surfaceText
                font.weight: choice.isCurrent ? Font.Medium : Font.Normal
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        MouseArea {
            id: choiceMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: choice.clicked()
        }
    }

    component ProfileRow: StyledRect {
        id: row
        required property var profile
        required property bool isCurrent
        signal selected()

        width: parent.width
        height: 42
        radius: Theme.cornerRadius
        color: row.isCurrent ? Theme.primaryContainer : (rowMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh)

        Row {
            anchors.fill: parent
            anchors.margins: Theme.spacingS
            spacing: Theme.spacingS

            DIcon {
                name: row.profile.icon
                color: row.isCurrent ? Theme.primary : Theme.surfaceText
                anchors.verticalCenter: parent.verticalCenter
            }

            Column {
                width: parent.width - 72
                spacing: 0
                anchors.verticalCenter: parent.verticalCenter

                StyledText {
                    text: row.profile.name
                    font.pixelSize: Theme.fontSizeMedium
                    font.weight: row.isCurrent ? Font.Medium : Font.Normal
                    color: Theme.surfaceText
                }

                StyledText {
                    text: row.profile.hint
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.surfaceVariantText
                }
            }

            DIcon {
                visible: row.isCurrent
                name: "check_circle"
                color: Theme.primary
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: row.selected()
        }
    }

    component ToggleRow: StyledRect {
        id: toggleRow
        required property string icon
        required property string title
        required property string subtitle
        required property bool checked
        signal toggled()

        width: parent.width
        height: 48
        radius: Theme.cornerRadius
        color: toggleMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh

        Row {
            anchors.fill: parent
            anchors.margins: Theme.spacingS
            spacing: Theme.spacingS

            DIcon {
                name: toggleRow.icon
                color: toggleRow.checked ? Theme.primary : Theme.surfaceVariantText
                anchors.verticalCenter: parent.verticalCenter
            }

            Column {
                width: parent.width - 82
                spacing: 0
                anchors.verticalCenter: parent.verticalCenter

                StyledText {
                    text: toggleRow.title
                    font.pixelSize: Theme.fontSizeMedium
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }

                StyledText {
                    text: toggleRow.subtitle
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.surfaceVariantText
                }
            }

            StyledText {
                text: toggleRow.checked ? "开" : "关"
                font.pixelSize: Theme.fontSizeMedium
                font.weight: Font.Medium
                color: toggleRow.checked ? Theme.primary : Theme.surfaceVariantText
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        MouseArea {
            id: toggleMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: toggleRow.toggled()
        }
    }

    component ProfilePanel: Column {
        id: panel

        spacing: Theme.spacingS
        topPadding: Theme.spacingS
        bottomPadding: Theme.spacingS

        Item {
            width: parent.width
            height: 36

            StyledText {
                text: "Dolby 音效"
                font.pixelSize: Theme.fontSizeLarge
                font.weight: Font.Normal
                color: Theme.surfaceText
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
            }

            StyledText {
                text: root.available ? root.profileLabel : "不可用"
                font.pixelSize: Theme.fontSizeMedium
                color: Theme.surfaceVariantText
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        StyledText {
            text: "场景"
            font.pixelSize: Theme.fontSizeSmall
            font.weight: Font.Medium
            color: Theme.surfaceVariantText
        }

        Repeater {
            model: root.profiles.length

            ProfileRow {
                required property int index
                profile: root.profiles[index]
                isCurrent: root.profiles[index].id === root.currentProfile
                onSelected: root.switchProfile(root.profiles[index].id)
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.surfaceVariantText
            opacity: 0.2
        }

        StyledText {
            text: "屏幕方向调音"
            font.pixelSize: Theme.fontSizeSmall
            font.weight: Font.Medium
            color: Theme.surfaceVariantText
        }

        Row {
            width: parent.width
            spacing: Theme.spacingS

            ChoiceButton {
                width: (parent.width - Theme.spacingS) / 2
                label: "横屏"
                icon: "screen_rotation"
                isCurrent: root.currentOrientation === "landscape"
                onClicked: root.switchOrientation("landscape")
            }

            ChoiceButton {
                width: (parent.width - Theme.spacingS) / 2
                label: "竖屏"
                icon: "screen_rotation"
                isCurrent: root.currentOrientation === "portrait"
                onClicked: root.switchOrientation("portrait")
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.surfaceVariantText
            opacity: 0.2
        }

        ToggleRow {
            icon: "graphic_eq"
            title: "后级增强"
            subtitle: "LSP 软压缩 + 真峰限幅 (B2)"
            checked: root.currentPost === "loud"
            onToggled: root.togglePost()
        }

        StyledText {
            visible: root.actionError !== ""
            width: parent.width
            text: root.actionError
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.error
            wrapMode: Text.WordWrap
        }

        StyledText {
            width: parent.width
            text: "场景切换即时生效（SIGHUP，不重启音频图）；后级增强开关会短暂重启音频服务。"
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.surfaceVariantText
            wrapMode: Text.WordWrap
        }
    }

    ccDetailContent: Component {
        Rectangle {
            width: parent.width
            height: parent.height
            radius: Theme.cornerRadius
            color: Theme.nestedSurface
            border.color: Theme.outlineMedium
            border.width: Theme.layerOutlineWidth
            clip: true

            ProfilePanel {
                id: detailPanel
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Theme.spacingM
            }

            Binding {
                target: root
                property: "ccDetailHeight"
                value: Math.min(detailPanel.implicitHeight + Theme.spacingM * 2, 620)
            }
        }
    }
}
