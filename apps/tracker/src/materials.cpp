#include <QDir>
#include <QImage>
#include <QPainter>
#include <QRandomGenerator>
#include <cmath>

// A repeatable, seamless grain. Small fibres sit above the broad, curved
// growth rings. Paper and painted steel use the same light at finer scales.
static QImage texture(const QString &name)
{
    // A few flecks of bare paper where the rubber stamp missed a fibre.
    if (name == "ink") {
        QImage ink(225,90,QImage::Format_ARGB32_Premultiplied);
        ink.fill(Qt::transparent);
        QPainter painter(&ink);
        painter.setRenderHint(QPainter::Antialiasing);
        QRandomGenerator rng(119);
        for (int i=0; i<190; ++i) {
            const double x = rng.bounded(225), y = rng.bounded(90);
            const double w = 0.7 + rng.generateDouble()*2.8, h = 0.8 + rng.generateDouble()*1.6;
            painter.fillRect(QRectF(x,y,w,h), QColor(252,242,214,rng.bounded(92,190)));
        }
        painter.end();
        return ink;
    }
    const bool wood = name == "oak";
    const int w = wood ? 1536 : 320, h = wood ? 768 : 320;
    QImage image(w,h,QImage::Format_ARGB32_Premultiplied);
    QRandomGenerator rng(75);
    const auto noise = [&] { return rng.generateDouble() - .5; };
    for (int y = 0; y < h; ++y) {
        auto line = reinterpret_cast<QRgb *>(image.scanLine(y));
        const double v = 6.28318530718*y/h;
        double fibre = 0;
        for (int x = 0; x < w; ++x) {
            fibre = .91*fibre + noise();
            if (wood) {
                const double u = 6.28318530718*x/w;
                const double g = v + .045*sin(u + 3*sin(v)) + .028*sin(2*u-v) + .014*sin(3*u+5*v);
                const double growth = 58*g + 3*sin(g*8+u) + 1.4*sin(6*g-u) + .2*sin(7*u+v);
                const double ring = pow(.5+.5*cos(growth),9);
                const double level = 9*sin(g*6) + 5*cos(g*9) - 14*ring + 4*sin(205*g+sin(2*u))
                                    + 9*fibre+13*noise()+4*sin(309*g);
                line[x] = qRgb(qBound(0, int(123+level),255), qBound(0,int(71+level*.74),255),
                               qBound(0,int(42+level*.48),255));
            } else {
                const double n = noise()+.2*noise()+.1*fibre;
                const int alpha = std::min(255,int(std::abs(n)*(name == "paper" ? 29 : 20)));
                line[x] = qPremultiply(n<0 ? qRgba(65,35,11,alpha) : qRgba(255,255,247,alpha));
            }
        }
    }
    return image;
}

// The cabinet has no runtime inputs. Bake lossless tiles once per build.
int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    const QDir output(QString::fromLocal8Bit(argv[1]));
    if (!output.mkpath(".")) return 1;
    for (const QString name : {"oak", "steel", "paper", "ink"}) {
        const auto file = output.filePath(name + ".png");
        if (!texture(name).save(file, "PNG")) {
            qCritical("Failed to write %s", qPrintable(file));
            return 1;
        }
    }
    return 0;
}
