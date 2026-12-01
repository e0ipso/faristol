import QtQuick

// Artwork is drawn in normalized cover coordinates so the same plate fits a small jacket or a full contents page.
Item {
    id: plate
    property int motif: 0
    property color paper
    property color ink
    property color spot
    onPaperChanged: art.requestPaint()
    onInkChanged: art.requestPaint()
    onSpotChanged: art.requestPaint()
    onMotifChanged: art.requestPaint()
    clip: true
    Canvas {
        id: art
        anchors.fill: parent
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(width/400,height/160)
            c.fillStyle = plate.paper
            c.fillRect(0,0,400,160)
            function poly(points, color) {
                c.beginPath(); c.moveTo(points[0],points[1])
                for(let i=2;i<points.length;i+=2)c.lineTo(points[i],points[i+1])
                c.closePath();c.fillStyle=color;c.fill()
            }
            function disc(x,y,r,color) {
                c.fillStyle=color;c.beginPath();c.arc(x,y,r,0,2*Math.PI);c.fill()
            }
            switch(plate.motif % 6) {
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
            default: // Contour lines around two overlapping hills.
                c.lineWidth=5
                for(let i=-3;i<15;i++){
                    c.strokeStyle=i%5===0?plate.spot:plate.ink;c.beginPath()
                    c.moveTo(-20,80+i*11);c.bezierCurveTo(55,160+i*11,115,-65+i*11,205,20+i*11)
                    c.bezierCurveTo(300,138+i*11,340,-26+i*11,420,22+i*11);c.stroke()
                }
            }
        }
    }
}
