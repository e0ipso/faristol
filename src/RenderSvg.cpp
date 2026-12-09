// Renders an SVG to a square PNG with Qt SVG, the renderer that also draws the app icon at runtime.
//
//   faristol-render-svg <input.svg> <output.png> <size>
//
// The image fills <size> x <size> pixels and keeps the aspect ratio of the SVG, centred on a
// transparent background. The build uses it for the macOS .icns (cmake/FaristolMacIcon.cmake),
// because qlmanage draws an SVG at its own width and height, not at the size it is asked for.
//
// It prints "art <x> <y> <width> <height>", the box of the pixels that are not transparent, so a
// test can check that the art fills the image.
//
// Exit status: 0 the PNG is written, 1 the SVG cannot be read or the PNG cannot be written,
// 2 usage error.

#include <algorithm>

#include <QImage>
#include <QPainter>
#include <QRect>
#include <QString>
#include <QSvgRenderer>
#include <QTextStream>

namespace
{
// The smallest rectangle that has every pixel of `image` that is not fully transparent.
QRect opaqueBox(const QImage &image)
{
    int left = image.width(), top = image.height(), right = -1, bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) == 0)
                continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    return right < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

// The largest rectangle with the aspect ratio of `art` that fits in a `size` square, centred.
QRectF fitted(QSizeF art, int size)
{
    art.scale(size, size, Qt::KeepAspectRatio);
    return QRectF((size - art.width()) / 2, (size - art.height()) / 2, art.width(), art.height());
}
} // namespace

int main(int argc, char **argv)
{
    QTextStream err(stderr);
    bool sizeOk = false;
    const int size = argc == 4 ? QString::fromLocal8Bit(argv[3]).toInt(&sizeOk) : 0;
    if (!sizeOk || size < 1 || size > 4096) {
        err << "usage: faristol-render-svg <input.svg> <output.png> <size from 1 to 4096>\n";
        return 2;
    }
    const auto input = QString::fromLocal8Bit(argv[1]);
    const auto output = QString::fromLocal8Bit(argv[2]);

    QSvgRenderer renderer(input);
    if (!renderer.isValid() || renderer.viewBoxF().isEmpty()) {
        err << "faristol-render-svg: cannot read " << input << '\n';
        return 1;
    }
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        renderer.render(&painter, fitted(renderer.viewBoxF().size(), size));
    }
    if (!image.save(output, "PNG")) {
        err << "faristol-render-svg: cannot write " << output << '\n';
        return 1;
    }
    const auto box = opaqueBox(image.convertToFormat(QImage::Format_ARGB32));
    QTextStream(stdout) << "art " << box.x() << ' ' << box.y() << ' ' << box.width() << ' ' << box.height() << '\n';
    return 0;
}
