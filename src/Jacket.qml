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
            function poly(points, color) {
                c.beginPath(); c.moveTo(points[0],points[1])
                for(let i=2;i<points.length;i+=2)c.lineTo(points[i],points[i+1])
                c.closePath();c.fillStyle=color;c.fill()
            }
            function disc(x,y,r,color) {
                c.fillStyle=color;c.beginPath();c.arc(x,y,r,0,2*Math.PI);c.fill()
            }
            switch (plate.motif) {
            case 0: // Folded ribbons, alternating printed face and reverse.
                for (let i=-1;i<5;i++) {
                    const x=i*102
                    poly([x,160,x+76,-8,x+131,-8,x+57,160],plate.ink)
                    poly([x+57,160,x+131,-8,x+116,81,x+82,160],plate.spot)
                }
                break
            case 1: // Nested circuit traces.
                c.lineWidth=7
                for(let i=0;i<13;i++) {
                    c.strokeStyle=i%4===0 ? plate.spot : plate.ink
                    c.beginPath();c.moveTo(-10,160-i*13);c.lineTo(115-i*5,160-i*13)
                    c.lineTo(200-i*5,75-i*13);c.lineTo(249+i*5,75-i*13)
                    c.lineTo(326+i*5,152-i*13);c.lineTo(420,152-i*13);c.stroke()
                }
                break
            case 2: // Two offset rosettes.
                for (const flower of [[117,100,95,plate.ink],[317,36,73,plate.spot]]) {
                    c.save();c.translate(flower[0],flower[1])
                    for(let i=0;i<14;i++){c.rotate(Math.PI/7);c.fillStyle=flower[3];c.beginPath()
                        c.moveTo(0,0);c.bezierCurveTo(8,-49,48,-flower[2],0,-flower[2])
                        c.bezierCurveTo(-29,-flower[2]+9,-10,-15,0,0);c.fill()}
                    disc(0,0,13,plate.paper);c.restore()
                }
                break
            case 3: // Interlocking isometric blocks.
                for(let j=-1;j<3;j++)for(let i=-1;i<6;i++) {
                    let x=i*96+(j%2)*48,y=j*73
                    poly([x,y,x+47,y+24,x,y+49,x-47,y+24],plate.spot)
                    poly([x-47,y+24,x,y+49,x,y+96,x-47,y+72],plate.ink)
                }
                break
            case 4: // Cut-paper citrus sections.
                for(const fruit of [[50,132,88],[211,16,75],[350,145,98]]) {
                    let x=fruit[0],y=fruit[1],r=fruit[2]
                    disc(x,y,r,plate.ink);disc(x,y,r-7,plate.paper)
                    for(let i=0;i<10;i++){c.beginPath();c.moveTo(x,y);c.arc(x,y,r-15,i*.628+.045,(i+1)*.628-.045)
                        c.closePath();c.fillStyle=i%3===0?plate.spot:plate.ink;c.fill()}
                    disc(x,y,6,plate.paper)
                }
                break
            case 5: // Contour lines around two overlapping hills.
                c.lineWidth=5
                for(let i=-3;i<15;i++){
                    c.strokeStyle=i%5===0?plate.spot:plate.ink;c.beginPath()
                    c.moveTo(-20,80+i*11);c.bezierCurveTo(55,160+i*11,115,-65+i*11,205,20+i*11)
                    c.bezierCurveTo(300,138+i*11,340,-26+i*11,420,22+i*11);c.stroke()
                }
                break
            case 6: // Diamonds with offset inlays.
                for (let row = 0; row < 4; ++row) {
                    for (let col = -1; col < 6; ++col) {
                        const x = col * 80 + (row % 2) * 40
                        const y = row * 48 + 8
                        poly([x, y - 22, x + 37, y, x, y + 22, x - 37, y],
                             col % 2 === 0 ? plate.ink : plate.spot)
                        poly([x, y - 15, x + 15, y - 6, x, y + 3, x - 15, y - 6],
                             plate.paper)
                    }
                }
                break
            case 7: // A single set of orbital rings with crossing satellites.
                c.lineWidth = 3
                c.strokeStyle = plate.ink
                for (let r = 30; r < 240; r += 19) {
                    c.beginPath()
                    c.arc(143, 111, r, 0, 2 * Math.PI)
                    c.stroke()
                }
                disc(143, 111, 21, plate.ink)
                disc(200, 66, 14, plate.spot)
                disc(269, 44, 18, plate.spot)
                disc(321, 151, 11, plate.spot)
                break
            case 8: // Alternating herringbone planks.
                for (let col = 0; col < 10; ++col) {
                    const x = col * 40
                    const slope = col % 2 === 0 ? 23 : -23
                    for (let row = -1; row < 6; ++row) {
                        const y = row * 33 + (col % 2 === 0 ? 0 : 23)
                        poly([x, y, x + 37, y + slope, x + 37, y + slope + 28, x, y + 28],
                             (row + col) % 4 === 0 ? plate.spot : plate.ink)
                    }
                }
                break
            case 9: // Three stepped terraces.
                for (let tier = 0; tier < 3; ++tier) {
                    const x = tier * 64
                    const y = tier * 44 + 12
                    poly([x, y, x + 96, y, x + 96, y + 15, x + 163, y + 15,
                          x + 163, y + 30, x + 233, y + 30, x + 233, y + 45,
                          x + 301, y + 45, x + 301, y + 69, x, y + 69],
                         tier % 2 === 0 ? plate.ink : plate.spot)
                }
                break
            case 10: // Overlapping scallops.
                for (let row = -1; row < 4; ++row) {
                    for (let col = -1; col < 7; ++col) {
                        const x = col * 75 + (row % 2) * 37.5
                        const y = row * 49 + 21
                        disc(x, y, 42, row % 2 === 0 ? plate.spot : plate.ink)
                        disc(x, y, 32, plate.paper)
                        disc(x, y, 23, row % 2 === 0 ? plate.spot : plate.ink)
                    }
                }
                break
            case 11: // Eight-point stars on a diagonal lattice.
                for (let row = 0; row < 3; ++row) {
                    for (let col = -1; col < 6; ++col) {
                        const x = col * 88 + (row % 2) * 44 + 20
                        const y = row * 60 + 22
                        const points = []
                        for (let point = 0; point < 16; ++point) {
                            const angle = point * Math.PI / 8
                            const radius = point % 2 === 0 ? 29 : 9
                            points.push(x + radius * Math.cos(angle), y + radius * Math.sin(angle))
                        }
                        poly(points, row % 2 === 0 ? plate.ink : plate.spot)
                    }
                }
                break
            case 12: // Arcade of tall nested arches.
                for (let col = -1; col < 5; ++col) {
                    const x = col * 112 + 40
                    for (let ring = 0; ring < 3; ++ring) {
                        const r = 50 - ring * 14
                        c.beginPath()
                        c.moveTo(x - r, 160)
                        c.lineTo(x - r, 78)
                        c.arc(x, 78, r, Math.PI, 2 * Math.PI)
                        c.lineTo(x + r, 160)
                        c.closePath()
                        c.fillStyle = [plate.ink, plate.spot, plate.paper][ring]
                        c.fill()
                    }
                }
                break
            case 13: // Basket weave.
                for (let row = 0; row < 4; ++row) {
                    for (let col = 0; col < 10; ++col) {
                        const vertical = (row + col) % 2 === 0
                        for (let stripe = 0; stripe < 3; ++stripe) {
                            c.fillStyle = stripe === 1 ? plate.spot : plate.ink
                            c.fillRect(col * 40 + (vertical ? 4 + stripe * 12 : 2),
                                       row * 40 + (vertical ? 2 : 4 + stripe * 12),
                                       vertical ? 8 : 36, vertical ? 36 : 8)
                        }
                    }
                }
                break
            case 14: // Rows of hourglasses.
                for (let row = 0; row < 3; ++row) {
                    for (let col = 0; col < 8; ++col) {
                        const x = col * 54
                        const y = row * 54
                        poly([x, y + 3, x + 49, y + 3, x + 25, y + 27], plate.ink)
                        poly([x + 25, y + 27, x + 49, y + 51, x, y + 51], plate.spot)
                    }
                }
                break
            case 15: // Staggered grids of panes.
                c.fillStyle = plate.ink
                c.fillRect(0, 0, 400, 160)
                for (let row = 0; row < 3; ++row) {
                    for (let col = -1; col < 7; ++col) {
                        const x = col * 75 + (row % 2) * 37.5
                        const y = row * 56 + 8
                        c.fillStyle = plate.paper
                        c.fillRect(x, y, 24, 40)
                        c.fillRect(x + 29, y, 39, 15)
                        c.fillStyle = plate.spot
                        c.fillRect(x + 29, y + 20, 39, 20)
                    }
                }
                break
            case 16: // Radial wedges around a low sun.
                for (let ray = 0; ray < 15; ++ray) {
                    const angle = ray * Math.PI / 15
                    const end = angle + Math.PI / 26
                    poly([288, 157, 288 - 370 * Math.cos(angle), 157 - 370 * Math.sin(angle),
                          288 - 370 * Math.cos(end), 157 - 370 * Math.sin(end)],
                         ray % 3 === 0 ? plate.spot : plate.ink)
                }
                disc(288, 157, 54, plate.paper)
                disc(288, 157, 45, plate.spot)
                break
            case 17: // Square spirals arranged edge to edge.
                c.lineWidth = 5
                for (let col = 0; col < 4; ++col) {
                    const x = col * 105
                    c.strokeStyle = col % 2 === 0 ? plate.ink : plate.spot
                    c.beginPath()
                    c.moveTo(x + 7, 160)
                    c.lineTo(x + 7, 12)
                    c.lineTo(x + 93, 12)
                    c.lineTo(x + 93, 145)
                    c.lineTo(x + 22, 145)
                    c.lineTo(x + 22, 27)
                    c.lineTo(x + 78, 27)
                    c.lineTo(x + 78, 130)
                    c.lineTo(x + 37, 130)
                    c.lineTo(x + 37, 42)
                    c.lineTo(x + 63, 42)
                    c.lineTo(x + 63, 108)
                    c.stroke()
                }
                break
            case 18: // Angular mountain silhouettes.
                poly([0, 139, 86, 34, 128, 83, 223, 4, 344, 142, 400, 88, 400, 160, 0, 160],
                     plate.spot)
                poly([0, 160, 70, 91, 143, 141, 283, 47, 400, 153, 400, 160],
                     plate.ink)
                poly([259, 63, 283, 47, 308, 70, 282, 64, 272, 71], plate.paper)
                break
            case 19: // Honeycomb with alternating solid and open cells.
                for (let row = -1; row < 4; ++row) {
                    for (let col = -1; col < 8; ++col) {
                        const x = col * 65 + (row % 2) * 32.5
                        const y = row * 53
                        poly([x, y - 34, x + 29, y - 17, x + 29, y + 17, x, y + 34,
                              x - 29, y + 17, x - 29, y - 17],
                             col % 3 === 0 ? plate.spot : plate.ink)
                        if ((row + col) % 2 === 0)
                            poly([x, y - 23, x + 20, y - 11, x + 20, y + 11, x, y + 23,
                                  x - 20, y + 11, x - 20, y - 11], plate.paper)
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
