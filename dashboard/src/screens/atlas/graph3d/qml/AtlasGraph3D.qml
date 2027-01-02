import QtQuick
import QtQuick3D
import RoguePlay.AtlasGraph3D 1.0

Item {
    id: root
    anchors.fill: parent

    // The ribbons keep their category hues as the surrounding desk changes.
    function graphInk(hue) {
        return graphTheme.surface.hslLightness > 0.5 ? Qt.darker(hue, 1.7) : hue
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: graphTheme.surface_alt }
            GradientStop { position: 0.55; color: graphTheme.surface }
            GradientStop { position: 1.0; color: graphTheme.bg }
        }
    }

    View3D {
        id: view3d
        anchors.fill: parent
        camera: mainCamera

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Transparent
            antialiasingMode: SceneEnvironment.MSAA
            antialiasingQuality: SceneEnvironment.High
        }

        PerspectiveCamera {
            id: mainCamera
            position: graph3dController.camPos
            eulerRotation: Qt.vector3d(-graph3dController.camPitchDeg, graph3dController.camYawDeg, 0)
            clipNear: 12.0
            clipFar: 4200.0
            fieldOfView: 44.0
        }

        DirectionalLight {
            eulerRotation: Qt.vector3d(-38, -24, 0)
            brightness: 1.15
            color: "#fff2dc"
        }

        DirectionalLight {
            eulerRotation: Qt.vector3d(25, 145, 0)
            brightness: 0.45
            color: "#8eb8e5"
        }

        // Subtle concentric perspective floor rings & compass spokes for 3D depth cues.
        Model {
            geometry: FloorRingsGeometry {
                innerRadius: graph3dController.innerRingRadius
                midRadius: graph3dController.midRingRadius
                outerRadius: graph3dController.outerRingRadius
                floorY: graph3dController.floorY
            }
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#c89a4a")
                opacity: 0.24
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }

        // --- Background / Dimmed 3D Relationship Ribbons ---
        // Dimmed to 18% when a node is focused/hovered (U0 spec §4.2), 62% otherwise.
        Model {
            geometry: graph3dController.solidBgGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#e6d2b5")
                opacity: graph3dController.backgroundEdgeOpacity
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }
        Model {
            geometry: graph3dController.dashedBgGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#e38b3b")
                opacity: graph3dController.backgroundEdgeOpacity
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }
        Model {
            geometry: graph3dController.bidirBgGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#46c496")
                opacity: graph3dController.backgroundEdgeOpacity
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }
        Model {
            geometry: graph3dController.undirBgGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#b58cf2")
                opacity: graph3dController.backgroundEdgeOpacity
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }

        // --- Active / 1-Hop Highlighted 3D Relationship Ribbons (~94% opacity) ---
        Model {
            geometry: graph3dController.solidActiveGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#f7dfb6")
                opacity: 0.94
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }
        Model {
            geometry: graph3dController.dashedActiveGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#f7a54a")
                opacity: 0.94
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }
        Model {
            geometry: graph3dController.bidirActiveGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#5ee2b0")
                opacity: 0.95
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }
        Model {
            geometry: graph3dController.undirActiveGeometry
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: root.graphInk("#cba4ff")
                opacity: 0.94
                alphaMode: PrincipledMaterial.Blend
                cullMode: Material.NoCulling
            }
        }

        // --- Pickable Billboarded Circular Portrait Nodes ---
        Texture {
            id: halo
            sourceItem: Rectangle {
                width: 128; height: 128; radius: 64
                color: "transparent"
                border.color: graphTheme.accent
                border.width: 3
            }
        }
        Repeater3D {
            model: graph3dController.nodesModel
            delegate: Node {
                id: nodeAnchor
                required property var modelData
                position: Qt.vector3d(modelData.x, modelData.y, modelData.z)
                eulerRotation: Qt.vector3d(-graph3dController.camPitchDeg, graph3dController.camYawDeg, 0)

                property real ringAlpha: 1.0
                SequentialAnimation on ringAlpha {
                    running: modelData.selected && !graph3dController.reducedMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 1.0; to: 0.55; duration: 1200; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 0.55; to: 1.0; duration: 1200; easing.type: Easing.InOutSine }
                }
                Model {
                    visible: nodeAnchor.modelData.selected
                    source: "#Rectangle"
                    z: 0.2
                    scale: portrait.scale
                    materials: PrincipledMaterial {
                        lighting: PrincipledMaterial.NoLighting
                        alphaMode: PrincipledMaterial.Blend
                        baseColorMap: halo
                        opacity: graph3dController.reducedMotion ? 1 : nodeAnchor.ringAlpha
                    }
                }

                // Built-in #Rectangle is 100x100 in XY facing +Z.
                Model {
                    id: portrait
                    objectName: "node:" + nodeAnchor.modelData.id
                    source: "#Rectangle"
                    pickable: true
                    property real diameterScale: (nodeAnchor.modelData.radius * 2.0) / 100.0
                    property real s: diameterScale * (nodeAnchor.modelData.selected ? 1.12 : (nodeAnchor.modelData.hovered ? 1.06 : 1.0))
                    scale: Qt.vector3d(s, s, 1.0)
                    materials: PrincipledMaterial {
                        lighting: PrincipledMaterial.NoLighting
                        alphaMode: PrincipledMaterial.Blend
                        cullMode: Material.NoCulling
                        opacity: nodeAnchor.modelData.opacity
                        baseColorMap: Texture {
                            textureData: PortraitTextureData {
                                controller: graph3dController
                                nodeId: nodeAnchor.modelData.id
                                revision: nodeAnchor.modelData.textureRev
                            }
                            generateMipmaps: true
                            magFilter: Texture.Linear
                            minFilter: Texture.Linear
                            mipFilter: Texture.Linear
                        }
                    }
                }
            }
        }
    }

    // --- Interactive Camera + Pick Layer ---
    MouseArea {
        id: interactionArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        hoverEnabled: true

        property real pressX: 0
        property real pressY: 0
        property real lastX: 0
        property real lastY: 0
        property bool dragged: false
        property bool panning: false
        property double lastHoverPickMs: 0

        onPressed: function(mouse) {
            pressX = mouse.x
            pressY = mouse.y
            lastX = mouse.x
            lastY = mouse.y
            dragged = false
            panning = (mouse.button === Qt.RightButton) ||
                      (mouse.button === Qt.MiddleButton) ||
                      ((mouse.modifiers & Qt.ShiftModifier) !== 0)
        }

        onPositionChanged: function(mouse) {
            if (pressed) {
                var dx = mouse.x - lastX
                var dy = mouse.y - lastY
                lastX = mouse.x
                lastY = mouse.y
                if (Math.hypot(mouse.x - pressX, mouse.y - pressY) > 4.0) {
                    dragged = true
                }
                if (panning) {
                    graph3dController.panBy(dx, dy, height)
                } else {
                    graph3dController.orbitBy(-dx * 0.36, dy * 0.30)
                }
            } else {
                var now = Date.now()
                if (now - lastHoverPickMs >= 36) {
                    lastHoverPickMs = now
                    var res = view3d.pick(mouse.x, mouse.y)
                    graph3dController.hoverFromPick(res.objectHit ? res.objectHit.objectName : "")
                }
            }
        }

        onReleased: function(mouse) {
            if (!dragged && mouse.button === Qt.LeftButton) {
                var res = view3d.pick(mouse.x, mouse.y)
                graph3dController.selectFromPick(res.objectHit ? res.objectHit.objectName : "")
            }
        }

        onDoubleClicked: function(mouse) {
            if (mouse.button === Qt.LeftButton) {
                var res = view3d.pick(mouse.x, mouse.y)
                if (res.objectHit) {
                    graph3dController.focusFromPick(res.objectHit.objectName)
                }
            }
        }

        onExited: graph3dController.hoverFromPick("")

        onWheel: function(wheel) {
            const delta = wheel.angleDelta.y
            if (delta !== 0) graph3dController.zoomBy(delta > 0 ? 0.88 : 1.136)
        }
    }

    // --- 2D Screen-Space Projected Labels (Crisp Native Qt HiDPI Typography) ---
    Item {
        id: labelOverlay
        anchors.fill: parent
        clip: true
        enabled: false
        visible: graph3dController.labelsVisible

        // Resolve all projected rectangles once per frame. Keep node names anchored to
        // their portraits and try nearby rows for edges sharing a busy midpoint.
        function placeLabels() {
            const labels = []
            for (const group of [nodeLabels, edgeLabels]) {
                for (let i = 0; i < group.count; ++i) {
                    const item = group.itemAt(i)
                    if (item && item.visible) labels.push(item)
                }
            }
            labels.sort((a, b) => a.priority - b.priority || a.proj.z - b.proj.z)
            const occupied = []
            for (const item of labels) {
                const step = item.height + 3
                const offsets = item.priority === 2 ? [0, -step, step, -2*step, 2*step, -3*step, 3*step] : [0]
                if (item.priority <= 0) {
                    const n = item.modelData
                    const p = view3d.mapFrom3DScene(Qt.vector3d(n.x, n.y, n.z))
                    const r = Math.abs(item.proj.y - p.y)
                    occupied.push({left: p.x - r, right: p.x + r, top: p.y - r, bottom: p.y + r})
                    const above = Math.floor(p.y - r - step - item.y)
                    offsets.push(above, step, above - step)
                }
                let placed = false
                for (const dy of offsets) {
                    const top = item.y + dy
                    const bottom = top + item.height
                    if (top < 0 || bottom > height) continue
                    const right = item.x + item.width
                    if (occupied.some(r => item.x < r.right + 3 && right + 3 > r.left &&
                                      top < r.bottom + 2 && bottom + 2 > r.top)) continue
                    occupied.push({left: item.x, right: right, top: top, bottom: bottom})
                    item.rowOffset = dy
                    placed = true
                    break
                }
                item.placed = placed
            }
        }

        component ProjectedLabel: Item {
            required property var modelData
            property int priority: 2
            property int rowOffset: 0
            property bool placed: false
            property real drop: 0
            readonly property vector3d proj: {
                void(graph3dController.cameraRev)
                void(view3d.width + view3d.height)
                const center = Qt.vector3d(modelData.x, modelData.y, modelData.z)
                return view3d.mapFrom3DScene(center.minus(mainCamera.up.times(drop)))
            }
            onVisibleChanged: Qt.callLater(labelOverlay.placeLabels)
            onProjChanged: Qt.callLater(labelOverlay.placeLabels)
            onWidthChanged: Qt.callLater(labelOverlay.placeLabels)
            onHeightChanged: Qt.callLater(labelOverlay.placeLabels)
            Component.onCompleted: Qt.callLater(labelOverlay.placeLabels)
        }

        // 1-hop active edge pills projected at 3D quadratic Bézier midpoints.
        Repeater {
            id: edgeLabels
            onItemRemoved: Qt.callLater(labelOverlay.placeLabels)
            model: graph3dController.activeEdgeLabelsModel
            delegate: ProjectedLabel {
                width: pill.width
                height: pill.height
                opacity: placed ? 1 : 0
                visible: proj.z > 0.0 && proj.x > -80 && proj.x < root.width + 80 &&
                         proj.y > -40 && proj.y < root.height + 40
                x: Math.round(proj.x - pill.width * 0.5)
                y: Math.round(proj.y - pill.height * 0.5)

                Rectangle {
                    id: pill
                    y: parent.rowOffset
                    width: edgeText.width + 14
                    height: edgeText.implicitHeight + 6
                    radius: 7
                    color: graphTheme.surface
                    border.width: 1
                    border.color: root.graphInk(modelData.color)

                    Text {
                        id: edgeText
                        anchors.centerIn: parent
                        text: modelData.text
                        color: graphTheme.text
                        font.pixelSize: graphTheme.fs_caption
                        font.weight: Font.DemiBold
                        width: Math.min(implicitWidth, 195)
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                }
            }
        }

        // Node nameplates projected cleanly underneath each 3D portrait medallion.
        Repeater {
            id: nodeLabels
            onItemRemoved: Qt.callLater(labelOverlay.placeLabels)
            model: graph3dController.nodesModel
            delegate: ProjectedLabel {
                priority: modelData.selected ? -1 : modelData.hovered ? 0 : (modelData.neighbor ? 1 : 3)
                drop: modelData.radius * (modelData.selected ? 1.12 : modelData.hovered ? 1.06 : 1)
                width: plate.width
                height: plate.height
                Behavior on opacity { NumberAnimation { duration: graph3dController.reducedMotion ? 0 : 90 } }
                // Distance LOD: focused/neighbor nodes stay 100% legible; distant unfocused fade softly.
                readonly property real distToCam: graph3dController.camPos.minus(Qt.vector3d(modelData.x, modelData.y, modelData.z)).length()
                visible: proj.z > 0.0 && proj.x > -90 && proj.x < root.width + 90 &&
                         proj.y > -30 && proj.y < root.height + 30 &&
                         (priority <= 1 || distToCam < 1350.0)
                opacity: !placed ? 0 : modelData.selected || modelData.hovered ? 1.0 :
                         (modelData.neighbor ? 0.96 :
                         Math.max(0.35, Math.min(0.95, modelData.opacity * (1.28 - distToCam / 1500.0))))
                x: Math.max(8, Math.min(root.width - plate.width - 8, Math.round(proj.x - plate.width * 0.5)))
                y: Math.max(8, Math.min(root.height - plate.height - 34, Math.round(proj.y + 4)))

                Rectangle {
                    id: plate
                    y: parent.rowOffset
                    width: nameLabel.implicitWidth + 14
                    height: nameLabel.implicitHeight + 6
                    radius: 8
                    color: modelData.selected ? graphTheme.selection_bg : graphTheme.surface
                    border.width: priority <= 0 ? 1.5 : 1.0
                    border.color: priority <= 0 ? graphTheme.accent : root.graphInk(modelData.accentHex)

                    Text {
                        id: nameLabel
                        anchors.centerIn: parent
                        text: modelData.labelText
                        color: modelData.selected ? graphTheme.selection_text : graphTheme.text
                        font.pixelSize: priority <= 0 ? graphTheme.fs_body :
                                        (distToCam > 1000 ? graphTheme.fs_caption : graphTheme.fs_small)
                        font.weight: priority <= 0 ? Font.Bold : Font.DemiBold
                    }
                }
            }
        }
    }

    // Subtle bottom-right interactive camera hint overlay.
    Rectangle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10
        width: Math.min(parent.width - 20, hintText.implicitWidth + 16)
        height: hintText.implicitHeight + 8
        radius: 6
        color: graphTheme.surface
        border.color: graphTheme.border
        border.width: 1

        Text {
            id: hintText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, root.width - 36)
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: "Drag: Orbit · Right-drag: Pan · Wheel: Zoom · Click: Select · 0 Fit · 1 Front · 2 3/4 · 3 Top · L Labels"
            color: graphTheme.muted
            font.pixelSize: graphTheme.fs_micro
        }
    }

    // Says what is missing while the index or the §7 graph has not arrived.
    Rectangle {
        id: emptyBanner
        z: 6
        visible: graph3dController.emptyMessage !== ""
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 480)
        height: emptyText.implicitHeight + 36
        radius: 10
        color: graphTheme.surface
        border.color: graphTheme.accent
        border.width: 1

        Text {
            id: emptyText
            anchors.fill: parent
            anchors.margins: 16
            text: graph3dController.emptyMessage
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: graphTheme.text
            font.pixelSize: graphTheme.fs_body
        }
    }
}
