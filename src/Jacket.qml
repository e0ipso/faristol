import QtQuick

// Crop the same artwork to each plate without changing its proportions.
Item {
    id: plate
    property int motif: 0
    property color paper
    property color ink
    property color spot
    property url imageSource
    property int imageWidthLimit: 1600
    readonly property bool imageReady: (customImage.item as Image)?.status === Image.Ready
    onPaperChanged: art.requestPaint()
    onInkChanged: art.requestPaint()
    onSpotChanged: art.requestPaint()
    onMotifChanged: art.requestPaint()
    clip: true
    Canvas {
        id: art
        visible: !plate.imageReady
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.fillStyle = plate.paper
            c.fillRect(0, 0, width, height)
            const artworkWidth = 400
            const artworkHeight = 160
            const scale = Math.max(width / artworkWidth, height / artworkHeight)
            c.translate((width - artworkWidth * scale) / 2, (height - artworkHeight * scale) / 2)
            c.scale(scale, scale)

            function poly(points, color, alpha) {
                c.save()
                if (alpha !== undefined)
                    c.globalAlpha = alpha
                c.beginPath()
                c.moveTo(points[0], points[1])
                for (let i = 2; i < points.length; i += 2)
                    c.lineTo(points[i], points[i + 1])
                c.closePath()
                c.fillStyle = color
                c.fill()
                c.restore()
            }
            function strokePoly(points, color, lineWidth, close, alpha) {
                c.save()
                if (alpha !== undefined)
                    c.globalAlpha = alpha
                c.beginPath()
                c.moveTo(points[0], points[1])
                for (let i = 2; i < points.length; i += 2)
                    c.lineTo(points[i], points[i + 1])
                if (close)
                    c.closePath()
                c.strokeStyle = color
                c.lineWidth = lineWidth
                c.stroke()
                c.restore()
            }
            function disc(x, y, r, color, alpha) {
                c.save()
                if (alpha !== undefined)
                    c.globalAlpha = alpha
                c.fillStyle = color
                c.beginPath()
                c.arc(x, y, r, 0, 2 * Math.PI)
                c.fill()
                c.restore()
            }
            function ring(x, y, r, color, lineWidth, alpha) {
                c.save()
                if (alpha !== undefined)
                    c.globalAlpha = alpha
                c.strokeStyle = color
                c.lineWidth = lineWidth
                c.beginPath()
                c.arc(x, y, r, 0, 2 * Math.PI)
                c.stroke()
                c.restore()
            }
            function rect(x, y, w, h, color, alpha) {
                c.save()
                if (alpha !== undefined)
                    c.globalAlpha = alpha
                c.fillStyle = color
                c.fillRect(x, y, w, h)
                c.restore()
            }
            function star4(x, y, r, color, alpha) {
                const k = r * 0.24
                poly([x, y - r, x + k, y - k, x + r, y, x + k, y + k,
                      x, y + r, x - k, y + k, x - r, y, x - k, y - k], color, alpha)
            }

            switch (plate.motif) {
            case 0: // Folded origami ribbons with crisp crease highlights and shadow folds.
                for (let i = -1; i < 6; ++i) {
                    const x = i * 84 - 12
                    // Soft cast shadow behind each ribbon
                    poly([x + 6, 168, x + 76, -8, x + 114, -8, x + 44, 168], plate.ink, 0.16)
                    // Primary dark ribbon face
                    poly([x, 168, x + 70, -8, x + 106, -8, x + 36, 168], plate.ink)
                    // Folded reverse face in spot
                    poly([x + 36, 168, x + 106, -8, x + 124, -8, x + 64, 168], plate.spot)
                    // Subtle mid-fold facet
                    poly([x + 36, 168, x + 106, -8, x + 98, 66, x + 52, 168], plate.ink, 0.22)
                    // Crisp paper ridge highlight along the fold
                    strokePoly([x + 36, 168, x + 106, -8], plate.paper, 1.4, false, 0.72)
                }
                break

            case 1: // Architectural chevron traces with varied weights and terminal nodes.
                poly([96, 164, 188, 76, 232, 76, 316, 164], plate.spot, 0.16)
                c.lineCap = "round"
                c.lineJoin = "round"
                for (let i = 0; i < 14; ++i) {
                    const isSpot = i % 3 === 0
                    const isHair = i % 3 === 2
                    const yL = 162 - i * 12
                    const x1 = 114 - i * 4.5
                    const x2 = 192 - i * 4.5
                    const yTop = 76 - i * 12
                    const x3 = 238 + i * 4.5
                    const x4 = 316 + i * 4.5
                    const yR = 154 - i * 12
                    strokePoly([-12, yL, x1, yL, x2, yTop, x3, yTop, x4, yR, 412, yR],
                               isSpot ? plate.spot : plate.ink,
                               isSpot ? 4.8 : (isHair ? 1.8 : 4.2),
                               false, isHair ? 0.55 : 1.0)
                    if (isSpot && yTop > -4 && yTop < 164) {
                        disc(x2, yTop, 4.2, plate.paper)
                        disc(x2, yTop, 2.4, plate.ink)
                        disc(x3, yTop, 4.2, plate.paper)
                        disc(x3, yTop, 2.4, plate.ink)
                    }
                }
                break

            case 2: // Catalan modernist rosettes (panot-inspired geometric blooms).
                for (const flower of [
                    [364, 146, 56, plate.spot, plate.ink, 0.24, 12],
                    [118, 98, 86, plate.ink, plate.spot, 1.0, 12],
                    [304, 42, 66, plate.spot, plate.ink, 1.0, 10]
                ]) {
                    const [cx, cy, r, main, accent, alpha, petals] = flower
                    c.save()
                    c.translate(cx, cy)
                    c.globalAlpha = alpha
                    // Soft outer halo ring
                    ring(0, 0, r + 9, main, 1.4, 0.35 * alpha)
                    // Alternating outer scalloped petals
                    for (let i = 0; i < petals; ++i) {
                        c.save()
                        c.rotate((i + 0.5) * 2 * Math.PI / petals)
                        c.fillStyle = accent
                        c.globalAlpha = 0.28 * alpha
                        c.beginPath()
                        c.moveTo(0, 0)
                        c.bezierCurveTo(r * 0.22, -r * 0.52, r * 0.24, -r * 0.94, 0, -r * 1.02)
                        c.bezierCurveTo(-r * 0.24, -r * 0.94, -r * 0.22, -r * 0.52, 0, 0)
                        c.fill()
                        c.restore()
                    }
                    // Primary sculpted petals
                    for (let i = 0; i < petals; ++i) {
                        c.save()
                        c.rotate(i * 2 * Math.PI / petals)
                        c.fillStyle = main
                        c.globalAlpha = alpha
                        c.beginPath()
                        c.moveTo(0, 0)
                        c.bezierCurveTo(r * 0.28, -r * 0.38, r * 0.26, -r * 0.86, 0, -r)
                        c.bezierCurveTo(-r * 0.26, -r * 0.86, -r * 0.28, -r * 0.38, 0, 0)
                        c.fill()
                        // Fine paper center vein on each petal
                        strokePoly([0, -r * 0.28, 0, -r * 0.72], plate.paper, 1.2, false, 0.55 * alpha)
                        c.restore()
                    }
                    // Concentric medallion heart
                    disc(0, 0, r * 0.28, plate.paper, alpha)
                    ring(0, 0, r * 0.22, main, 1.8, alpha)
                    disc(0, 0, r * 0.11, accent, alpha)
                    c.restore()
                }
                break

            case 3: // Tumbling isometric cubes with three-tone shading and inset facets.
                for (let j = -1; j < 4; ++j) {
                    for (let i = -1; i < 7; ++i) {
                        const x = i * 80 + (j % 2 === 0 ? 0 : 40)
                        const y = j * 62 - 6
                        // Top face (light tinted)
                        poly([x, y, x + 40, y + 21, x, y + 42, x - 40, y + 21], plate.spot, 0.26)
                        // Left face (medium spot)
                        poly([x - 40, y + 21, x, y + 42, x, y + 83, x - 40, y + 62], plate.spot)
                        // Right face (deep ink)
                        poly([x, y + 42, x + 40, y + 21, x + 40, y + 62, x, y + 83], plate.ink)
                        // Subtle inset diamond on alternating cube tops
                        if ((i + j) % 2 === 0)
                            poly([x, y + 10, x + 19, y + 21, x, y + 32, x - 19, y + 21], plate.paper, 0.85)
                        else
                            strokePoly([x, y + 9, x + 22, y + 21, x, y + 33, x - 22, y + 21], plate.ink, 1.2, true, 0.45)
                        // Crisp paper edge highlights
                        strokePoly([x - 40, y + 21, x, y + 42, x + 40, y + 21], plate.paper, 1.1, false, 0.55)
                        strokePoly([x, y + 42, x, y + 83], plate.paper, 0.9, false, 0.35)
                    }
                }
                break

            case 4: // Woodblock botanical citrus medallions with sculpted wedges and leaves.
                // Subtle botanical leaf sprigs in the negative space
                for (const leaf of [[136, 114, -0.55, 34], [286, 54, 0.65, 30], [128, 30, 0.4, 24]]) {
                    const [lx, ly, rot, len] = leaf
                    c.save()
                    c.translate(lx, ly)
                    c.rotate(rot)
                    c.fillStyle = plate.spot
                    c.globalAlpha = 0.28
                    c.beginPath()
                    c.moveTo(-len, 0)
                    c.quadraticCurveTo(0, -len * 0.52, len, 0)
                    c.quadraticCurveTo(0, len * 0.52, -len, 0)
                    c.fill()
                    strokePoly([-len * 0.85, 0, len * 0.85, 0], plate.ink, 1.2, false, 0.38)
                    c.restore()
                }
                for (const fruit of [[58, 128, 82, 10], [208, 22, 68, 8], [348, 134, 88, 10]]) {
                    const [x, y, r, segs] = fruit
                    // Outer rind and pith rings
                    disc(x, y, r, plate.ink)
                    disc(x, y, r - 5.5, plate.paper)
                    ring(x, y, r - 9, plate.spot, 1.6, 0.55)
                    // Sculpted rounded pulp wedges
                    const step = (2 * Math.PI) / segs
                    for (let i = 0; i < segs; ++i) {
                        const a0 = i * step + 0.08
                        const a1 = (i + 1) * step - 0.08
                        const am = (a0 + a1) * 0.5
                        const innerR = 9
                        const outerR = r - 13.5
                        c.save()
                        c.fillStyle = i % 3 === 0 ? plate.spot : plate.ink
                        c.beginPath()
                        c.moveTo(x + innerR * Math.cos(am), y + innerR * Math.sin(am))
                        c.lineTo(x + outerR * Math.cos(a0), y + outerR * Math.sin(a0))
                        c.arc(x, y, outerR, a0, a1)
                        c.closePath()
                        c.fill()
                        // Tiny seed teardrop near the inner apex on alternate wedges
                        if (i % 2 === 0)
                            disc(x + (innerR + 11) * Math.cos(am), y + (innerR + 11) * Math.sin(am), 2.1, plate.paper, 0.9)
                        c.restore()
                    }
                    disc(x, y, 6.5, plate.paper)
                    disc(x, y, 2.5, plate.spot)
                }
                break

            case 5: // Layered coastal topographic contours with tinted elevation bands.
                function wavePath(offset) {
                    c.beginPath()
                    c.moveTo(-20, 74 + offset)
                    c.bezierCurveTo(60, 152 + offset, 118, -56 + offset, 206, 26 + offset)
                    c.bezierCurveTo(298, 126 + offset, 342, -20 + offset, 420, 24 + offset)
                }
                // Translucent elevation bands
                for (const band of [[-26, 0.14], [18, 0.18], [62, 0.14]]) {
                    c.save()
                    c.globalAlpha = band[1]
                    c.fillStyle = plate.spot
                    wavePath(band[0])
                    c.lineTo(420, 180)
                    c.lineTo(-20, 180)
                    c.closePath()
                    c.fill()
                    c.restore()
                }
                // Varying-weight contour strokes
                for (let i = -4; i < 15; ++i) {
                    const isMajor = i % 4 === 0
                    const isSpot = i % 4 === 2
                    c.save()
                    c.strokeStyle = isSpot ? plate.spot : plate.ink
                    c.lineWidth = isMajor ? 4.4 : (isSpot ? 3.2 : 1.5)
                    c.globalAlpha = isMajor ? 1.0 : (isSpot ? 0.92 : 0.58)
                    wavePath(i * 11)
                    c.stroke()
                    c.restore()
                }
                break

            case 6: // Catalan hydraulic tile (rajola) diamond lattice with corner florets.
                for (let row = -1; row < 5; ++row) {
                    for (let col = -1; col < 7; ++col) {
                        const x = col * 76 + (row % 2 === 0 ? 0 : 38)
                        const y = row * 46 + 10
                        const primary = (row + col) % 2 === 0 ? plate.ink : plate.spot
                        const secondary = primary === plate.ink ? plate.spot : plate.ink
                        // Soft diamond backing
                        poly([x, y - 21, x + 35, y, x, y + 21, x - 35, y], primary, 0.18)
                        // Crisp outer diamond frame
                        poly([x, y - 18, x + 30, y, x, y + 18, x - 30, y], primary)
                        // Paper inner cutout
                        poly([x, y - 11.5, x + 19, y, x, y + 11.5, x - 19, y], plate.paper)
                        // Center jewel
                        poly([x, y - 5.5, x + 9, y, x, y + 5.5, x - 9, y], secondary)
                        // Corner 4-point floret at lattice meeting point
                        star4(x + 38, y, 6.5, plate.ink, 0.72)
                    }
                }
                break

            case 7: // Celestial astrolabe with orbital rings, degree markers, and satellites.
                {
                    const cx = 158
                    const cy = 92
                    // Soft celestial aura
                    disc(cx, cy, 74, plate.spot, 0.14)
                    // Concentric orbital rings with varied weights
                    const radii = [28, 44, 62, 82, 104, 128, 154, 182, 212]
                    for (let i = 0; i < radii.length; ++i) {
                        const r = radii[i]
                        ring(cx, cy, r, i % 3 === 1 ? plate.spot : plate.ink,
                             i % 3 === 0 ? 2.4 : 1.2, i % 3 === 0 ? 0.9 : 0.62)
                    }
                    // Astrolabe degree dots along the 104px orbital ring
                    for (let t = 0; t < 48; ++t) {
                        const a = (t * Math.PI * 2) / 48
                        const major = t % 4 === 0
                        disc(cx + 104 * Math.cos(a), cy + 104 * Math.sin(a),
                             major ? 2.2 : 1.1, major ? plate.ink : plate.spot, major ? 0.85 : 0.7)
                    }
                    // Primary central body with inner paper ring
                    disc(cx, cy, 19, plate.ink)
                    ring(cx, cy, 13, plate.paper, 1.4, 0.75)
                    disc(cx, cy, 6, plate.spot)
                    // Orbiting bodies
                    disc(cx + 82 * Math.cos(-0.68), cy + 82 * Math.sin(-0.68), 11, plate.paper)
                    disc(cx + 82 * Math.cos(-0.68), cy + 82 * Math.sin(-0.68), 8.5, plate.spot)
                    disc(cx + 154 * Math.cos(-0.34), cy + 154 * Math.sin(-0.34), 14, plate.ink)
                    ring(cx + 154 * Math.cos(-0.34), cy + 154 * Math.sin(-0.34), 19, plate.spot, 1.8)
                    disc(cx + 128 * Math.cos(0.42), cy + 128 * Math.sin(0.42), 7.5, plate.spot)
                    // Delicate 4-point star glints
                    star4(54, 42, 7, plate.ink, 0.8)
                    star4(344, 122, 8, plate.ink, 0.75)
                    star4(258, 132, 5.5, plate.spot, 0.9)
                    star4(362, 42, 6, plate.spot, 0.8)
                }
                break

            case 8: // Fine bookcloth herringbone parquet with tonal rhythm.
                for (let col = -1; col < 15; ++col) {
                    const x = col * 30
                    const even = col % 2 === 0
                    const slope = even ? 18 : -18
                    for (let row = -2; row < 10; ++row) {
                        const y = row * 22 + (even ? 0 : 18)
                        const mod = (row + col + 12) % 6
                        const color = mod === 0 ? plate.spot : plate.ink
                        const alpha = mod === 2 || mod === 5 ? 0.28 : (mod === 3 ? 0.65 : 1.0)
                        poly([x + 1.4, y + 1.4, x + 28.6, y + slope + 1.4,
                              x + 28.6, y + slope + 18.6, x + 1.4, y + 18.6], color, alpha)
                    }
                }
                break

            case 9: // Bauhaus stepped architectural terraces with arch and sun disc.
                // Subtle architectural hairline grid
                for (let gx = 40; gx < 400; gx += 40)
                    strokePoly([gx, 0, gx, 160], plate.ink, 0.8, false, 0.14)
                for (let gy = 32; gy < 160; gy += 32)
                    strokePoly([0, gy, 400, gy], plate.ink, 0.8, false, 0.14)
                // Terracotta sun disc
                disc(316, 56, 30, plate.spot)
                ring(316, 56, 38, plate.ink, 1.4, 0.45)
                // Stepped architectural planes with translucent overlap
                poly([0, 14, 120, 14, 120, 42, 200, 42, 200, 70, 280, 70, 280, 160, 0, 160],
                     plate.ink, 0.18)
                poly([0, 42, 92, 42, 92, 70, 176, 70, 176, 96, 256, 96, 256, 160, 0, 160],
                     plate.spot)
                poly([44, 68, 144, 68, 144, 96, 232, 96, 232, 124, 340, 124, 340, 160, 44, 160],
                     plate.ink)
                // Crisp paper arch cutout in the foreground terrace
                c.save()
                c.fillStyle = plate.paper
                c.beginPath()
                c.moveTo(104, 160)
                c.lineTo(104, 114)
                c.arc(128, 114, 24, Math.PI, 2 * Math.PI)
                c.lineTo(152, 160)
                c.closePath()
                c.fill()
                c.restore()
                // Accent dot in the arch
                disc(128, 118, 7, plate.spot)
                // Crisp terrace highlight rules
                strokePoly([0, 42, 92, 42, 92, 70, 176, 70], plate.paper, 1.5, false, 0.7)
                break

            case 10: // Seigaiha / Art Deco layered scallop waves.
                for (let row = -1; row < 6; ++row) {
                    for (let col = -1; col < 8; ++col) {
                        const x = col * 64 + (row % 2 === 0 ? 0 : 32)
                        const y = row * 34 + 18
                        const accent = row % 2 === 0 ? plate.ink : plate.spot
                        const alt = accent === plate.ink ? plate.spot : plate.ink
                        disc(x, y, 32, plate.paper)
                        disc(x, y, 30.5, accent)
                        disc(x, y, 24.5, plate.paper)
                        disc(x, y, 21.5, accent, 0.35)
                        disc(x, y, 16.5, plate.paper)
                        disc(x, y, 13, alt)
                        disc(x, y, 7.5, plate.paper)
                        disc(x, y, 3.8, accent)
                    }
                }
                break

            case 11: // Split-tone faceted Mediterranean compass stars on a fine lattice.
                for (let row = -1; row < 4; ++row) {
                    for (let col = -1; col < 6; ++col) {
                        const x = col * 84 + (row % 2 === 0 ? 0 : 42) + 20
                        const y = row * 56 + 24
                        // Hairline diamond lattice connecting stars
                        strokePoly([x, y - 42, x + 42, y, x, y + 42, x - 42, y], plate.ink, 1.0, true, 0.28)
                        // Small corner diamond at lattice midpoint
                        poly([x + 42, y - 6, x + 48, y, x + 42, y + 6, x + 36, y], plate.spot, 0.75)
                        // 8-point faceted compass star (each ray split into ink and spot halves)
                        const rays = 8
                        const outerR = 26
                        const innerR = 8.5
                        for (let r = 0; r < rays; ++r) {
                            const a = (r * Math.PI * 2) / rays
                            const aPrev = a - Math.PI / rays
                            const aNext = a + Math.PI / rays
                            const tipX = x + outerR * Math.cos(a)
                            const tipY = y + outerR * Math.sin(a)
                            poly([x, y, tipX, tipY,
                                  x + innerR * Math.cos(aPrev), y + innerR * Math.sin(aPrev)], plate.ink)
                            poly([x, y, tipX, tipY,
                                  x + innerR * Math.cos(aNext), y + innerR * Math.sin(aNext)], plate.spot)
                        }
                        disc(x, y, 4.2, plate.paper)
                        disc(x, y, 2.0, plate.ink)
                    }
                }
                break

            case 12: // Layered Mediterranean colonnade arches with keystones.
                // Background offset translucent arcade
                for (let col = -1; col < 6; ++col) {
                    const x = col * 86 + 43
                    c.save()
                    c.fillStyle = plate.spot
                    c.globalAlpha = 0.24
                    c.beginPath()
                    c.moveTo(x - 36, 160)
                    c.lineTo(x - 36, 54)
                    c.arc(x, 54, 36, Math.PI, 2 * Math.PI)
                    c.lineTo(x + 36, 160)
                    c.closePath()
                    c.fill()
                    c.restore()
                }
                // Foreground sculpted vaulted arches
                for (let col = -1; col < 6; ++col) {
                    const x = col * 86 + 16
                    for (const layer of [
                        [36, col % 2 === 0 ? plate.ink : plate.spot, 1.0],
                        [29, plate.paper, 1.0],
                        [24, col % 2 === 0 ? plate.spot : plate.ink, 0.85],
                        [18, plate.paper, 1.0]
                    ]) {
                        const [r, color, alpha] = layer
                        c.save()
                        c.fillStyle = color
                        c.globalAlpha = alpha
                        c.beginPath()
                        c.moveTo(x - r, 160)
                        c.lineTo(x - r, 72)
                        c.arc(x, 72, r, Math.PI, 2 * Math.PI)
                        c.lineTo(x + r, 160)
                        c.closePath()
                        c.fill()
                        c.restore()
                    }
                    // Keystone accent above each arch
                    disc(x, 26, 4.2, plate.ink)
                    disc(x, 26, 2.0, plate.paper)
                    // Fine vertical flute inside the arch opening
                    strokePoly([x, 76, x, 160], plate.ink, 1.0, false, 0.22)
                }
                break

            case 13: // Bauhaus woven bookcloth plaid with translucent overprint bands.
                // Broad translucent horizontal weft bands
                for (let y = 10; y < 160; y += 52) {
                    rect(0, y, 400, 22, plate.spot, 0.34)
                    rect(0, y + 26, 400, 7, plate.ink, 0.22)
                }
                // Broad translucent vertical warp bands
                for (let x = 14; x < 400; x += 64) {
                    rect(x, 0, 24, 160, plate.ink, 0.30)
                    rect(x + 30, 0, 8, 160, plate.spot, 0.32)
                }
                // Crisp opaque pinstripe threads
                for (let y = 10; y < 160; y += 52) {
                    strokePoly([0, y + 11, 400, y + 11], plate.ink, 1.8, false, 0.88)
                    strokePoly([0, y + 36, 400, y + 36], plate.paper, 1.2, false, 0.85)
                }
                for (let x = 14; x < 400; x += 64) {
                    strokePoly([x + 12, 0, x + 12, 160], plate.spot, 2.0, false, 0.92)
                    strokePoly([x + 44, 0, x + 44, 160], plate.ink, 1.2, false, 0.65)
                }
                // Crisp woven square knots at intersections
                for (let y = 10; y < 160; y += 52) {
                    for (let x = 14; x < 400; x += 64)
                        rect(x + 8, y + 7, 8, 8, plate.ink)
                }
                break

            case 14: // Marquetry hourglass & nested kite tessellation.
                for (let row = 0; row < 3; ++row) {
                    for (let col = 0; col < 8; ++col) {
                        const x = col * 52 - 4
                        const y = row * 54
                        // Subtle side kite lozenge
                        poly([x + 52, y + 2, x + 76, y + 27, x + 52, y + 52, x + 28, y + 27], plate.ink, 0.14)
                        // Upper hourglass wedge
                        poly([x + 3, y + 3, x + 49, y + 3, x + 26, y + 27], plate.ink)
                        poly([x + 13, y + 7, x + 39, y + 7, x + 26, y + 20], plate.paper, 0.88)
                        // Lower hourglass wedge
                        poly([x + 26, y + 27, x + 49, y + 51, x + 3, y + 51], plate.spot)
                        poly([x + 26, y + 34, x + 39, y + 47, x + 13, y + 47], plate.paper, 0.88)
                        // Central brass-like stud
                        disc(x + 26, y + 27, 3.2, plate.paper)
                        disc(x + 26, y + 27, 1.8, plate.ink)
                    }
                }
                break

            case 15: // Modernist clerestory stained-glass panes with quarter-arch accents.
                for (let row = 0; row < 3; ++row) {
                    for (let col = -1; col < 6; ++col) {
                        const x = col * 84 + (row % 2 === 0 ? 0 : 42)
                        const y = row * 54 + 2
                        // Main structural frame
                        rect(x, y, 80, 50, plate.ink, 0.14)
                        // Left tall pane
                        rect(x + 3, y + 3, 28, 44, (row + col) % 2 === 0 ? plate.ink : plate.spot)
                        // Subtle quarter-circle arch inlay in the right pane
                        c.save()
                        c.fillStyle = (row + col) % 2 === 0 ? plate.spot : plate.ink
                        c.beginPath()
                        c.moveTo(x + 35, y + 47)
                        c.lineTo(x + 35, y + 3)
                        c.arc(x + 35, y + 47, 42, -Math.PI / 2, 0)
                        c.closePath()
                        c.fill()
                        c.restore()
                        // Inner paper window highlight
                        rect(x + 11, y + 11, 12, 28, plate.paper, 0.9)
                        // Crisp leading grid lines
                        strokePoly([x + 3, y + 3, x + 77, y + 3, x + 77, y + 47, x + 3, y + 47], plate.ink, 1.6, true, 0.85)
                        strokePoly([x + 33, y + 3, x + 33, y + 47], plate.paper, 2.2)
                    }
                }
                break

            case 16: // Art Deco rising sunburst with radiant halos and horizon bars.
                {
                    const sx = 276
                    const sy = 142
                    // Soft radiant halo rings
                    ring(sx, sy, 86, plate.spot, 1.5, 0.45)
                    ring(sx, sy, 122, plate.ink, 1.2, 0.25)
                    // Tapered Art Deco rays
                    for (let ray = 0; ray < 18; ++ray) {
                        const angle = (ray * Math.PI) / 18
                        const widthAngle = Math.PI / 44
                        const isSpot = ray % 3 === 0
                        poly([sx, sy,
                              sx - 380 * Math.cos(angle - widthAngle), sy - 380 * Math.sin(angle - widthAngle),
                              sx - 380 * Math.cos(angle + widthAngle), sy - 380 * Math.sin(angle + widthAngle)],
                             isSpot ? plate.spot : plate.ink, isSpot ? 0.95 : 0.88)
                        // Delicate hairline ray between solid rays
                        const mid = angle + Math.PI / 36
                        strokePoly([sx, sy, sx - 380 * Math.cos(mid), sy - 380 * Math.sin(mid)],
                                   plate.ink, 1.0, false, 0.32)
                    }
                    // Layered sun disc
                    disc(sx, sy, 54, plate.paper)
                    disc(sx, sy, 46, plate.spot)
                    ring(sx, sy, 35, plate.paper, 2.0, 0.85)
                    disc(sx, sy, 24, plate.ink)
                    // Clean Deco horizon bars on the left
                    rect(18, 114, 134, 6, plate.paper)
                    rect(18, 115, 126, 4, plate.ink)
                    rect(18, 127, 168, 6, plate.paper)
                    rect(18, 128, 160, 4, plate.spot)
                }
                break

            case 17: // Architectural Greek-key meander fretwork with tinted backing blocks.
                c.lineCap = "square"
                for (let row = 0; row < 2; ++row) {
                    for (let col = 0; col < 5; ++col) {
                        const x = col * 80
                        const y = row * 80
                        const isInk = (row + col) % 2 === 0
                        if (isInk)
                            rect(x + 6, y + 6, 68, 68, plate.spot, 0.18)
                        // Outer meander spiral
                        strokePoly([x + 8, y + 74, x + 8, y + 8, x + 72, y + 8,
                                    x + 72, y + 66, x + 22, y + 66, x + 22, y + 22,
                                    x + 58, y + 22, x + 58, y + 52, x + 36, y + 52,
                                    x + 36, y + 36, x + 46, y + 36],
                                   isInk ? plate.ink : plate.spot, 4.4, false)
                        // Subtle companion hairline border
                        strokePoly([x + 2, y + 2, x + 78, y + 2, x + 78, y + 78, x + 2, y + 78],
                                   plate.ink, 0.9, true, 0.22)
                    }
                }
                break

            case 18: // Ukiyo-e / risograph layered mountain ridges with celestial disc & mist.
                // Celestial disc in the upper sky
                disc(316, 44, 18, plate.paper, 0.88)
                ring(316, 44, 18, plate.spot, 1.8, 0.8)
                ring(316, 44, 25, plate.spot, 1.0, 0.35)
                // Distant translucent ridge
                poly([0, 108, 64, 44, 134, 88, 224, 24, 314, 92, 376, 50, 400, 68, 400, 160, 0, 160],
                     plate.spot, 0.34)
                // Mid-distance ridge
                poly([0, 132, 92, 54, 168, 108, 262, 36, 356, 114, 400, 84, 400, 160, 0, 160],
                     plate.spot)
                // Lit slope facet on mid peak
                poly([262, 36, 312, 78, 274, 68, 256, 78], plate.paper, 0.42)
                // Horizontal mist band between mid and foreground ridges
                rect(0, 108, 400, 12, plate.paper, 0.32)
                // Foreground deep ridge
                poly([0, 160, 74, 86, 152, 134, 234, 72, 336, 144, 400, 104, 400, 160],
                     plate.ink)
                // Crisp sunlit ridge facets on foreground peaks
                poly([74, 86, 98, 102, 82, 98, 68, 106], plate.paper, 0.85)
                poly([234, 72, 266, 95, 242, 88, 222, 98], plate.paper, 0.85)
                // Fine horizon reflection lines at base
                strokePoly([28, 148, 142, 148], plate.paper, 1.5, false, 0.5)
                strokePoly([226, 152, 364, 152], plate.paper, 1.5, false, 0.45)
                break

            case 19: // Faceted architectural honeycomb with alternating open and solid cells.
                for (let row = -1; row < 5; ++row) {
                    for (let col = -1; col < 9; ++col) {
                        const x = col * 58 + (row % 2 === 0 ? 0 : 29)
                        const y = row * 50 + 4
                        const r = 30
                        const pts = []
                        for (let k = 0; k < 6; ++k) {
                            const a = (k * Math.PI) / 3 - Math.PI / 2
                            pts.push(x + r * Math.cos(a), y + r * Math.sin(a))
                        }
                        const kind = (row * 2 + col + 12) % 4
                        if (kind === 0) {
                            poly(pts, plate.ink)
                            // Inner paper hex outline
                            const inner = []
                            for (let k = 0; k < 6; ++k) {
                                const a = (k * Math.PI) / 3 - Math.PI / 2
                                inner.push(x + 19 * Math.cos(a), y + 19 * Math.sin(a))
                            }
                            strokePoly(inner, plate.paper, 1.5, true, 0.72)
                            disc(x, y, 5, plate.spot)
                        } else if (kind === 1) {
                            poly(pts, plate.spot)
                            // Faceted isometric shadow half
                            poly([x, y, pts[0], pts[1], pts[2], pts[3], pts[4], pts[5]], plate.ink, 0.24)
                            strokePoly(pts, plate.paper, 1.6, true)
                        } else if (kind === 2) {
                            poly(pts, plate.spot, 0.24)
                            strokePoly(pts, plate.ink, 2.2, true)
                            const inner = []
                            for (let k = 0; k < 6; ++k) {
                                const a = (k * Math.PI) / 3 - Math.PI / 2
                                inner.push(x + 13 * Math.cos(a), y + 13 * Math.sin(a))
                            }
                            poly(inner, plate.ink)
                        } else {
                            strokePoly(pts, plate.ink, 1.6, true, 0.65)
                            disc(x, y, 4.5, plate.spot, 0.85)
                        }
                    }
                }
                break
            }
        }
    }
    Loader {
        id: customImage
        anchors.fill: parent
        active: plate.imageSource.toString() !== ""
        sourceComponent: Image {
            source: plate.imageSource
            sourceSize.width: plate.imageWidthLimit
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: plate.imageReady
            Rectangle {
                anchors.fill: parent
                z: -1
                color: plate.paper
            }
        }
    }
}
