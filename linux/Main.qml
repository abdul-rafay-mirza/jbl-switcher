import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

ApplicationWindow {
    id: win
    visible: true
    width: 460; height: 430
    minimumWidth: 440; minimumHeight: 380
    title: "JBL 255NC"
    color: "#15171c"

    function toggle() {
        if (visibility === Window.FullScreen) showNormal(); else showFullScreen()
    }
    Shortcut { sequence: "F11"; onActivated: win.toggle() }
    Shortcut { sequence: "Escape"; onActivated: win.showNormal() }
    Shortcut { sequence: "4"; onActivated: backend.press("off") }
    Shortcut { sequence: "R"; onActivated: backend.press("status") }
    Shortcut { sequence: "3"; onActivated: backend.press("talkthru") }
    Shortcut { sequence: "2"; onActivated: backend.press("ambient") }
    Shortcut { sequence: "1"; onActivated: backend.press("anc") }

    component Round: AbstractButton {
        id: round
        property string source
        implicitWidth: 38; implicitHeight: 38
        background: Rectangle {
            radius: width / 2
            color: "#20232b"
            border.width: 2
            border.color: round.hovered || round.visualFocus ? "#5a6172" : color
        }
        contentItem: Item {
            Image { anchors.centerIn: parent; source: round.source; sourceSize: Qt.size(18, 18) }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Item {
                Layout.preferredWidth: 34; Layout.preferredHeight: 34
                Image {
                    id: avatar
                    anchors.fill: parent
                    source: Qt.resolvedUrl("icon.png")
                    sourceSize: Qt.size(68, 68)
                    fillMode: Image.PreserveAspectCrop
                    visible: false
                }
                Rectangle {
                    id: circle
                    anchors.fill: parent
                    radius: width / 2
                    visible: false
                    layer.enabled: true
                }
                MultiEffect {
                    anchors.fill: parent
                    source: avatar
                    maskEnabled: true
                    maskSource: circle
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
            }
            Label { text: "Tune 255NC"; color: "#e8eaf0"; font.pixelSize: 18; font.bold: true; Layout.fillWidth: true }
            Round {
                source: icons.refresh
                enabled: !backend.busy
                onClicked: backend.press("status")
            }
            Round { source: icons.full; onClicked: win.toggle() }
        }

        Item {
            Layout.fillWidth: true; Layout.fillHeight: true
            Image {
                anchors.centerIn: parent
                width: Math.min(parent.width, 420); height: Math.min(parent.height, 300)
                source: picture
                sourceSize: Qt.size(840, 600)
                fillMode: Image.PreserveAspectFit
                smooth: true; mipmap: true
            }
        }

        GridLayout {
            Layout.alignment: Qt.AlignHCenter
            columns: 2
            rowSpacing: 10; columnSpacing: 10
            Repeater {
                model: ["anc", "ambient", "talkthru", "off"]
                delegate: AbstractButton {
                    id: tile
                    required property string modelData
                    property bool active: backend.mode === modelData
                    Layout.preferredWidth: 196; Layout.preferredHeight: 56
                    enabled: !backend.busy
                    opacity: enabled ? 1 : 0.6
                    onClicked: backend.press(modelData)
                    background: Rectangle {
                        radius: 16
                        color: tile.active ? "#33241b" : "#20232b"
                        border.width: 2
                        border.color: tile.active ? "#ff7a29" : tile.hovered || tile.visualFocus ? "#5a6172" : color
                        Behavior on color { ColorAnimation { duration: 150 } }
                    }
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: 10
                            Image {
                                anchors.verticalCenter: parent.verticalCenter
                                source: icons[tile.modelData]
                                sourceSize: Qt.size(28, 28)
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: names[tile.modelData]
                                color: tile.active ? "#ff9a5c" : "#e8eaf0"
                            }
                        }
                    }
                }
            }
        }

        Label {
            text: backend.status
            color: "#9aa1b1"
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
    }
}
