#pragma once

#include "../core/AppSettings.h"
#include "SmoothUi.h"

#include <QColor>
#include <QColorDialog>
#include <QDialog>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QPushButton>
#include <QSignalBlocker>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace lumina {

struct AlbumIconSpec {
    QString key;
    QString labelRu;
    QString labelEn;
};

inline const QList<AlbumIconSpec>& albumIconPack() {
    static const QList<AlbumIconSpec> kPack = {
        {QStringLiteral("heart"),    QStringLiteral("Любимое"),     QStringLiteral("Heart")},
        {QStringLiteral("camera"),   QStringLiteral("Фотографии"),  QStringLiteral("Camera")},
        {QStringLiteral("mountain"), QStringLiteral("Природа"),     QStringLiteral("Landscape")},
        {QStringLiteral("person"),   QStringLiteral("Люди"),        QStringLiteral("People")},
        {QStringLiteral("home"),     QStringLiteral("Семья / Дом"), QStringLiteral("Home")},
        {QStringLiteral("plane"),    QStringLiteral("Поездки"),     QStringLiteral("Travel")},
        {QStringLiteral("flame"),    QStringLiteral("Яркое"),       QStringLiteral("Featured")},
        {QStringLiteral("music"),    QStringLiteral("События"),     QStringLiteral("Music")},
        {QStringLiteral("palette"),  QStringLiteral("Арт"),         QStringLiteral("Art")},
        {QStringLiteral("gamepad"),  QStringLiteral("Игры"),        QStringLiteral("Gaming")},
        {QStringLiteral("crown"),    QStringLiteral("Лучшее"),      QStringLiteral("Best")},
        {QStringLiteral("bolt"),     QStringLiteral("Моменты"),     QStringLiteral("Moments")},
    };
    return kPack;
}

inline const QStringList& albumPresetColors() {
    static const QStringList kColors = {
        QStringLiteral("#C084FC"), // Brand Violet
        QStringLiteral("#FACC15"), // Star Gold
        QStringLiteral("#FB7185"), // Rose
        QStringLiteral("#38BDF8"), // Sky Blue
        QStringLiteral("#34D399"), // Emerald
        QStringLiteral("#F97316"), // Orange
        QStringLiteral("#60A5FA"), // Cobalt
        QStringLiteral("#F472B6"), // Pink
    };
    return kColors;
}

inline const QStringList& albumPresetEmojis() {
    static const QStringList kEmojis = {
        QStringLiteral("📸"), QStringLiteral("❤️"), QStringLiteral("⭐"), QStringLiteral("🔥"),
        QStringLiteral("🌍"), QStringLiteral("🏠"), QStringLiteral("🎮"), QStringLiteral("🎨"),
        QStringLiteral("🐱"), QStringLiteral("🌸"), QStringLiteral("🎬"), QStringLiteral("✨"),
    };
    return kEmojis;
}

inline bool isEmojiAlbumIcon(const QString& key) {
    return key.startsWith(QStringLiteral("emoji:")) && key.size() > 6;
}

inline QString extractAlbumEmoji(const QString& key) {
    return isEmojiAlbumIcon(key) ? key.mid(6) : QString();
}

inline void resolveAlbumIconColors(const QString& colorHex, QColor& outFill, QColor& outStroke) {
    QColor custom(colorHex.trimmed());
    if (!custom.isValid()) {
        outFill = QColor(0xC0, 0x84, 0xFC);
        outStroke = QColor(0x7E, 0x22, 0xCE);
        return;
    }
    outFill = custom;
    if (custom.lightness() > 110) {
        outStroke = custom.darker(155);
    } else {
        outStroke = custom.lighter(155);
    }
}

inline void drawAlbumPresetIcon(QPainter& p,
                                 const QRectF& box,
                                 const QString& key,
                                 const QColor& strokeCol = QColor(0x7E, 0x22, 0xCE),
                                 const QColor& fillCol = QColor(0xC0, 0x84, 0xFC),
                                 bool darkHalo = false) {
    if (key.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    if (isEmojiAlbumIcon(key)) {
        const QString emoji = extractAlbumEmoji(key);
        QFont ef(QStringLiteral("Segoe UI Emoji"));
        ef.setPixelSize(std::max(10, static_cast<int>(std::round(std::min(box.width(), box.height()) * 0.86))));
        p.setFont(ef);
        p.drawText(box, Qt::AlignCenter, emoji);
        p.restore();
        return;
    }

    const double x = box.x();
    const double y = box.y();
    const double w = box.width();
    const double h = box.height();
    const double penW = std::clamp(w * 0.085, 1.0, 1.7);

    auto pt = [&](double nx, double ny) {
        return QPointF(x + nx * w, y + ny * h);
    };

    QPainterPath mainPath;
    QPainterPath innerCut;

    if (key == QLatin1String("heart")) {
        mainPath.moveTo(pt(0.50, 0.86));
        mainPath.cubicTo(pt(0.14, 0.62), pt(0.08, 0.30), pt(0.28, 0.18));
        mainPath.cubicTo(pt(0.40, 0.11), pt(0.49, 0.20), pt(0.50, 0.28));
        mainPath.cubicTo(pt(0.51, 0.20), pt(0.60, 0.11), pt(0.72, 0.18));
        mainPath.cubicTo(pt(0.92, 0.30), pt(0.86, 0.62), pt(0.50, 0.86));
        mainPath.closeSubpath();
    } else if (key == QLatin1String("camera")) {
        mainPath.moveTo(pt(0.14, 0.30));
        mainPath.lineTo(pt(0.30, 0.30));
        mainPath.lineTo(pt(0.38, 0.18));
        mainPath.lineTo(pt(0.62, 0.18));
        mainPath.lineTo(pt(0.70, 0.30));
        mainPath.lineTo(pt(0.86, 0.30));
        mainPath.quadTo(pt(0.92, 0.30), pt(0.92, 0.38));
        mainPath.lineTo(pt(0.92, 0.76));
        mainPath.quadTo(pt(0.92, 0.84), pt(0.84, 0.84));
        mainPath.lineTo(pt(0.16, 0.84));
        mainPath.quadTo(pt(0.08, 0.84), pt(0.08, 0.76));
        mainPath.lineTo(pt(0.08, 0.38));
        mainPath.quadTo(pt(0.08, 0.30), pt(0.14, 0.30));
        mainPath.closeSubpath();
        innerCut.addEllipse(pt(0.50, 0.56), w * 0.16, h * 0.16);
    } else if (key == QLatin1String("mountain")) {
        QPolygonF m;
        m << pt(0.08, 0.82) << pt(0.38, 0.28) << pt(0.56, 0.58)
          << pt(0.70, 0.40) << pt(0.92, 0.82);
        mainPath.addPolygon(m);
        mainPath.closeSubpath();
        innerCut.addEllipse(pt(0.75, 0.24), w * 0.11, h * 0.11);
    } else if (key == QLatin1String("person")) {
        mainPath.addEllipse(pt(0.50, 0.30), w * 0.18, h * 0.18);
        QPainterPath shoulders;
        shoulders.moveTo(pt(0.16, 0.86));
        shoulders.cubicTo(pt(0.16, 0.56), pt(0.84, 0.56), pt(0.84, 0.86));
        shoulders.closeSubpath();
        mainPath.addPath(shoulders);
    } else if (key == QLatin1String("home")) {
        QPolygonF house;
        house << pt(0.50, 0.14) << pt(0.90, 0.48) << pt(0.78, 0.48)
              << pt(0.78, 0.86) << pt(0.22, 0.86) << pt(0.22, 0.48)
              << pt(0.10, 0.48);
        mainPath.addPolygon(house);
        mainPath.closeSubpath();
        innerCut.addRoundedRect(QRectF(x + w * 0.42, y + h * 0.56, w * 0.16, h * 0.28), 1.2, 1.2);
    } else if (key == QLatin1String("plane")) {
        QPolygonF pl;
        pl << pt(0.88, 0.14) << pt(0.62, 0.38) << pt(0.86, 0.72) << pt(0.74, 0.78)
           << pt(0.46, 0.54) << pt(0.30, 0.70) << pt(0.32, 0.86) << pt(0.22, 0.90)
           << pt(0.18, 0.74) << pt(0.10, 0.70) << pt(0.14, 0.60) << pt(0.30, 0.62)
           << pt(0.46, 0.46) << pt(0.22, 0.26) << pt(0.28, 0.14) << pt(0.62, 0.34);
        mainPath.addPolygon(pl);
        mainPath.closeSubpath();
    } else if (key == QLatin1String("flame")) {
        mainPath.moveTo(pt(0.52, 0.12));
        mainPath.cubicTo(pt(0.76, 0.32), pt(0.84, 0.54), pt(0.74, 0.74));
        mainPath.cubicTo(pt(0.66, 0.86), pt(0.52, 0.89), pt(0.46, 0.88));
        mainPath.cubicTo(pt(0.24, 0.84), pt(0.18, 0.62), pt(0.28, 0.44));
        mainPath.cubicTo(pt(0.33, 0.36), pt(0.38, 0.42), pt(0.40, 0.46));
        mainPath.cubicTo(pt(0.38, 0.30), pt(0.46, 0.18), pt(0.52, 0.12));
        mainPath.closeSubpath();
    } else if (key == QLatin1String("music")) {
        mainPath.addEllipse(pt(0.26, 0.74), w * 0.14, h * 0.12);
        mainPath.addEllipse(pt(0.72, 0.66), w * 0.14, h * 0.12);
        QPolygonF stems;
        stems << pt(0.34, 0.72) << pt(0.34, 0.22) << pt(0.86, 0.14)
              << pt(0.86, 0.64) << pt(0.78, 0.64) << pt(0.78, 0.27)
              << pt(0.42, 0.33) << pt(0.42, 0.72);
        mainPath.addPolygon(stems);
    } else if (key == QLatin1String("palette")) {
        mainPath.moveTo(pt(0.50, 0.14));
        mainPath.cubicTo(pt(0.82, 0.14), pt(0.92, 0.38), pt(0.84, 0.56));
        mainPath.cubicTo(pt(0.78, 0.66), pt(0.64, 0.62), pt(0.64, 0.74));
        mainPath.cubicTo(pt(0.64, 0.86), pt(0.50, 0.88), pt(0.38, 0.84));
        mainPath.cubicTo(pt(0.16, 0.78), pt(0.08, 0.56), pt(0.14, 0.36));
        mainPath.cubicTo(pt(0.20, 0.20), pt(0.34, 0.14), pt(0.50, 0.14));
        mainPath.closeSubpath();
        innerCut.addEllipse(pt(0.34, 0.38), w * 0.075, h * 0.075);
        innerCut.addEllipse(pt(0.54, 0.30), w * 0.075, h * 0.075);
        innerCut.addEllipse(pt(0.68, 0.44), w * 0.075, h * 0.075);
    } else if (key == QLatin1String("gamepad")) {
        mainPath.moveTo(pt(0.26, 0.28));
        mainPath.lineTo(pt(0.74, 0.28));
        mainPath.cubicTo(pt(0.88, 0.28), pt(0.94, 0.54), pt(0.88, 0.76));
        mainPath.cubicTo(pt(0.84, 0.86), pt(0.72, 0.80), pt(0.64, 0.68));
        mainPath.lineTo(pt(0.36, 0.68));
        mainPath.cubicTo(pt(0.28, 0.80), pt(0.16, 0.86), pt(0.12, 0.76));
        mainPath.cubicTo(pt(0.06, 0.54), pt(0.12, 0.28), pt(0.26, 0.28));
        mainPath.closeSubpath();
        innerCut.addEllipse(pt(0.32, 0.48), w * 0.08, h * 0.08);
        innerCut.addEllipse(pt(0.68, 0.48), w * 0.08, h * 0.08);
    } else if (key == QLatin1String("crown")) {
        QPolygonF cr;
        cr << pt(0.14, 0.78) << pt(0.10, 0.30) << pt(0.34, 0.50)
           << pt(0.50, 0.20) << pt(0.66, 0.50) << pt(0.90, 0.30)
           << pt(0.86, 0.78);
        mainPath.addPolygon(cr);
        mainPath.closeSubpath();
    } else if (key == QLatin1String("bolt")) {
        QPolygonF bt;
        bt << pt(0.56, 0.10) << pt(0.22, 0.54) << pt(0.48, 0.54)
           << pt(0.40, 0.90) << pt(0.78, 0.44) << pt(0.52, 0.44);
        mainPath.addPolygon(bt);
        mainPath.closeSubpath();
    }

    if (darkHalo) {
        p.setPen(QPen(QColor(15, 23, 42, 210), penW + 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(mainPath);
    }

    p.setPen(QPen(strokeCol, penW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(fillCol);
    p.drawPath(mainPath);

    if (!innerCut.isEmpty()) {
        if (key == QLatin1String("mountain")) {
            p.drawPath(innerCut);
        } else {
            p.setPen(QPen(strokeCol, std::max(0.9, penW * 0.8), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(fillCol.lighter(165));
            p.drawPath(innerCut);
        }
    }

    p.restore();
}

inline QIcon makeAlbumPresetIcon(const QString& key,
                                 int size = 20,
                                 bool darkHalo = false,
                                 const QString& colorHex = QString()) {
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    QColor fillCol, strokeCol;
    resolveAlbumIconColors(colorHex, fillCol, strokeCol);
    drawAlbumPresetIcon(p, QRectF(1.0, 1.0, size - 2.0, size - 2.0), key,
                        strokeCol, fillCol, darkHalo);
    return QIcon(pm);
}

class AlbumPropertiesDialog : public QDialog {
public:
    AlbumPropertiesDialog(bool createMode,
                          const QString& initialName,
                          const QString& initialIconKey,
                          const QString& initialIconColor = QString(),
                          QWidget* parent = nullptr)
        : QDialog(parent),
          createMode_(createMode),
          selectedKey_(initialIconKey),
          selectedColor_(initialIconColor.isEmpty() ? QStringLiteral("#C084FC") : initialIconColor) {
        setWindowIcon(QIcon(QStringLiteral(":/icons/lumina.png")));
        setModal(true);
        setMinimumWidth(450);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(10);

        titleLbl_ = new QLabel(this);
        root->addWidget(titleLbl_);

        if (createMode_) {
            nameEdit_ = new QLineEdit(initialName, this);
            nameEdit_->setFixedHeight(36);
            root->addWidget(nameEdit_);
        }

        // Vector icons grid
        iconHintLbl_ = new QLabel(this);
        root->addWidget(iconHintLbl_);

        auto* gridWrap = new QWidget(this);
        gridWrap->setObjectName(QStringLiteral("iconGridWrap"));
        auto* grid = new QGridLayout(gridWrap);
        grid->setContentsMargins(10, 10, 10, 10);
        grid->setSpacing(8);

        const auto& pack = albumIconPack();
        for (int i = 0; i < pack.size(); ++i) {
            const AlbumIconSpec& spec = pack[i];
            auto* btn = new QPushButton(gridWrap);
            btn->setObjectName(QStringLiteral("albumIconTile"));
            btn->setCheckable(true);
            btn->setFixedSize(56, 44);
            btn->setIcon(makeAlbumPresetIcon(spec.key, 24, false, selectedColor_));
            btn->setIconSize(QSize(24, 24));
            btn->setToolTip(trUi(spec.labelRu, spec.labelEn));
            btn->setProperty("iconKey", spec.key);
            btn->setChecked(selectedKey_ == spec.key);
            grid->addWidget(btn, i / 6, i % 6);
            iconButtons_.append(btn);

            connect(btn, &QPushButton::clicked, this, [this, spec]() {
                if (emojiEdit_) {
                    const QSignalBlocker sb(emojiEdit_);
                    emojiEdit_->clear();
                }
                selectKey(spec.key);
            });
        }
        root->addWidget(gridWrap);

        // Color picker row (preset swatches + custom any color button)
        colorHintLbl_ = new QLabel(this);
        root->addWidget(colorHintLbl_);

        auto* colorRow = new QHBoxLayout();
        colorRow->setSpacing(6);
        for (const QString& hex : albumPresetColors()) {
            auto* swBtn = new QPushButton(this);
            swBtn->setObjectName(QStringLiteral("colorDotBtn"));
            swBtn->setCheckable(true);
            swBtn->setFixedSize(28, 28);
            swBtn->setProperty("skipSmoothPaint", true);
            swBtn->setProperty("hexColor", hex);
            swBtn->setChecked(selectedColor_.compare(hex, Qt::CaseInsensitive) == 0);
            colorRow->addWidget(swBtn);
            colorButtons_.append(swBtn);

            connect(swBtn, &QPushButton::clicked, this, [this, hex]() {
                selectColor(hex);
            });
        }
        customColorBtn_ = new QPushButton(this);
        customColorBtn_->setFixedHeight(28);
        colorRow->addWidget(customColorBtn_);
        colorRow->addStretch();
        root->addLayout(colorRow);

        // Custom Emoji row
        emojiHintLbl_ = new QLabel(this);
        root->addWidget(emojiHintLbl_);

        auto* emojiWrap = new QWidget(this);
        emojiWrap->setObjectName(QStringLiteral("iconGridWrap"));
        auto* emojiLay = new QVBoxLayout(emojiWrap);
        emojiLay->setContentsMargins(10, 8, 10, 10);
        emojiLay->setSpacing(8);

        auto* emojiPresetsRow = new QHBoxLayout();
        emojiPresetsRow->setSpacing(4);
        for (const QString& em : albumPresetEmojis()) {
            auto* eb = new QPushButton(em, emojiWrap);
            eb->setObjectName(QStringLiteral("emojiTileBtn"));
            eb->setCheckable(true);
            eb->setFixedSize(30, 30);
            const QString key = QStringLiteral("emoji:") + em;
            eb->setProperty("iconKey", key);
            eb->setChecked(selectedKey_ == key);
            QFont ef(QStringLiteral("Segoe UI Emoji"), 13);
            eb->setFont(ef);
            emojiPresetsRow->addWidget(eb);
            emojiButtons_.append(eb);

            connect(eb, &QPushButton::clicked, this, [this, em, key]() {
                if (emojiEdit_) {
                    const QSignalBlocker sb(emojiEdit_);
                    emojiEdit_->setText(em);
                }
                selectKey(key);
            });
        }
        emojiLay->addLayout(emojiPresetsRow);

        auto* customEmojiRow = new QHBoxLayout();
        customEmojiRow->setSpacing(8);
        emojiEdit_ = new QLineEdit(emojiWrap);
        emojiEdit_->setFixedHeight(32);
        emojiEdit_->setMaxLength(12);
        if (isEmojiAlbumIcon(selectedKey_)) {
            emojiEdit_->setText(extractAlbumEmoji(selectedKey_));
        }
        connect(emojiEdit_, &QLineEdit::textChanged, this, [this](const QString& txt) {
            const QString trimmed = txt.trimmed();
            if (!trimmed.isEmpty()) {
                selectKey(QStringLiteral("emoji:") + trimmed);
            }
        });
        customEmojiRow->addWidget(emojiEdit_, 1);
        emojiLay->addLayout(customEmojiRow);
        root->addWidget(emojiWrap);

        auto* btnRow = new QHBoxLayout();
        btnRow->setSpacing(8);
        clearIconBtn_ = new QPushButton(this);
        clearIconBtn_->setFixedHeight(34);
        okBtn_ = new QPushButton(this);
        okBtn_->setObjectName(QStringLiteral("primaryBtn"));
        okBtn_->setFixedHeight(34);
        cancelBtn_ = new QPushButton(this);
        cancelBtn_->setFixedHeight(34);

        btnRow->addWidget(clearIconBtn_);
        btnRow->addStretch();
        btnRow->addWidget(cancelBtn_);
        btnRow->addWidget(okBtn_);
        root->addLayout(btnRow);

        btnFilter_ = installSmoothButtons(this, AppSettings::instance().effectiveDarkTheme());

        connect(customColorBtn_, &QPushButton::clicked, this, [this]() {
            const QColor cur(selectedColor_);
            const QColor picked = QColorDialog::getColor(
                cur.isValid() ? cur : QColor(0xC0, 0x84, 0xFC),
                this,
                trUi(QStringLiteral("Выберите цвет иконки"), QStringLiteral("Choose Icon Color")));
            if (picked.isValid()) {
                selectColor(picked.name(QColor::HexRgb));
            }
        });
        connect(clearIconBtn_, &QPushButton::clicked, this, [this]() {
            if (emojiEdit_) {
                const QSignalBlocker sb(emojiEdit_);
                emojiEdit_->clear();
            }
            selectKey(QString());
            if (!createMode_) accept();
        });
        connect(okBtn_, &QPushButton::clicked, this, [this]() {
            if (createMode_ && nameEdit_ && nameEdit_->text().trimmed().isEmpty()) {
                nameEdit_->setFocus();
                return;
            }
            accept();
        });
        connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
        if (nameEdit_) {
            connect(nameEdit_, &QLineEdit::returnPressed, okBtn_, &QPushButton::click);
            nameEdit_->setFocus();
        }

        retranslate();
        applyStyle();
        refreshColorSwatches();
    }

    QString albumName() const { return nameEdit_ ? nameEdit_->text().trimmed() : QString(); }
    QString selectedIconKey() const { return selectedKey_; }
    QString selectedIconColor() const { return selectedColor_; }

private:
    void selectKey(const QString& key) {
        selectedKey_ = key;
        for (QPushButton* b : iconButtons_) {
            b->setChecked(b->property("iconKey").toString() == selectedKey_);
        }
        for (QPushButton* b : emojiButtons_) {
            b->setChecked(b->property("iconKey").toString() == selectedKey_);
        }
    }

    void selectColor(const QString& hex) {
        selectedColor_ = hex;
        for (QPushButton* b : iconButtons_) {
            const QString k = b->property("iconKey").toString();
            b->setIcon(makeAlbumPresetIcon(k, 24, false, selectedColor_));
        }
        refreshColorSwatches();
    }

    void refreshColorSwatches() {
        const bool dark = AppSettings::instance().effectiveDarkTheme();
        for (QPushButton* b : colorButtons_) {
            const QString hex = b->property("hexColor").toString();
            const bool active = (selectedColor_.compare(hex, Qt::CaseInsensitive) == 0);
            b->setChecked(active);
            const QString ring = active
                                     ? (dark ? QStringLiteral("2.5px solid #FFFFFF") : QStringLiteral("2.5px solid #0F172A"))
                                     : QStringLiteral("1px solid rgba(255,255,255,40)");
            b->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: %1; border: %2; border-radius: 14px; padding: 0px; }"
                "QPushButton:hover { border: 2px solid #A855F7; }")
                                 .arg(hex, ring));
        }
        if (customColorBtn_) {
            customColorBtn_->setProperty("swatchColor", selectedColor_);
            customColorBtn_->update();
        }
    }

    void retranslate() {
        if (createMode_) {
            setWindowTitle(trUi(QStringLiteral("Новый альбом"), QStringLiteral("New Album")));
            titleLbl_->setText(trUi(QStringLiteral("Название альбома:"), QStringLiteral("Album name:")));
            if (nameEdit_) {
                nameEdit_->setPlaceholderText(trUi(QStringLiteral("Например: Отпуск, Скриншоты, Семья..."),
                                                   QStringLiteral("e.g. Vacation, Screenshots, Family...")));
            }
            iconHintLbl_->setText(trUi(QStringLiteral("Иконка вместо миниатюры (в стиле «Избранное»):"),
                                       QStringLiteral("Icon instead of thumbnail (Favorite star style):")));
            okBtn_->setText(trUi(QStringLiteral("Создать"), QStringLiteral("Create")));
        } else {
            setWindowTitle(trUi(QStringLiteral("Внешний вид альбома"), QStringLiteral("Album Appearance")));
            titleLbl_->setText(trUi(QStringLiteral("Выберите иконку, цвет или эмодзи для альбома"),
                                    QStringLiteral("Choose an icon, color, or emoji for the album")));
            iconHintLbl_->setText(trUi(QStringLiteral("Иконка заменяет миниатюру в левой панели:"),
                                       QStringLiteral("Replaces thumbnail in the left sidebar:")));
            okBtn_->setText(trUi(QStringLiteral("Применить"), QStringLiteral("Apply")));
        }
        colorHintLbl_->setText(trUi(QStringLiteral("Цвет иконки (любой):"), QStringLiteral("Icon color (any):")));
        customColorBtn_->setText(trUi(QStringLiteral("Выбрать цвет..."), QStringLiteral("Pick Color...")));
        emojiHintLbl_->setText(trUi(QStringLiteral("Или используйте свой эмодзи (Win + .):"),
                                    QStringLiteral("Or use your own emoji (Win + .):")));
        if (emojiEdit_) {
            emojiEdit_->setPlaceholderText(trUi(QStringLiteral("Вставьте или выберите эмодзи (напр. 📷, 🌴, 🐶)..."),
                                              QStringLiteral("Type or paste any emoji (e.g. 📷, 🌴, 🐶)...")));
        }
        clearIconBtn_->setText(trUi(QStringLiteral("Обычная миниатюра"), QStringLiteral("Use Photo Thumb")));
        cancelBtn_->setText(trUi(QStringLiteral("Отмена"), QStringLiteral("Cancel")));
    }

    void applyStyle() {
        const bool dark = AppSettings::instance().effectiveDarkTheme();
        if (btnFilter_) btnFilter_->setDarkTheme(dark);

        if (dark) {
            setStyleSheet(QStringLiteral(
                "QDialog { background-color: #181920; color: #F1F5F9; }"
                "QWidget#iconGridWrap { background-color: #1E212B; border: 1px solid #2E3342; border-radius: 10px; }"
                "QLabel { color: #E2E8F0; font-size: 12px; font-weight: 600; background: transparent; }"
                "QLineEdit { background-color: #14161D; border: 1px solid #383D4E; border-radius: 8px; padding: 0 12px; color: #F8FAFC; font-size: 13px; }"
                "QLineEdit:focus { border: 1.5px solid #A855F7; }"
                "QPushButton#albumIconTile, QPushButton#emojiTileBtn { background-color: #252936; border: 1px solid #353B4E; border-radius: 9px; padding: 0px; }"
                "QPushButton#albumIconTile:hover, QPushButton#emojiTileBtn:hover { background-color: #2E2640; border-color: #A855F7; }"
                "QPushButton#albumIconTile:checked, QPushButton#emojiTileBtn:checked { background-color: #3B1D63; border: 2px solid #A855F7; }"
            ));
        } else {
            setStyleSheet(QStringLiteral(
                "QDialog { background-color: #FFFFFF; color: #0F172A; }"
                "QWidget#iconGridWrap { background-color: #F8FAFC; border: 1px solid #E2E8F0; border-radius: 10px; }"
                "QLabel { color: #1E293B; font-size: 12px; font-weight: 600; background: transparent; }"
                "QLineEdit { background-color: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 8px; padding: 0 12px; color: #0F172A; font-size: 13px; }"
                "QLineEdit:focus { border: 1.5px solid #A855F7; }"
                "QPushButton#albumIconTile, QPushButton#emojiTileBtn { background-color: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 9px; padding: 0px; }"
                "QPushButton#albumIconTile:hover, QPushButton#emojiTileBtn:hover { background-color: #FAF5FF; border-color: #A855F7; }"
                "QPushButton#albumIconTile:checked, QPushButton#emojiTileBtn:checked { background-color: #F3E8FF; border: 2px solid #A855F7; }"
            ));
        }
    }

    bool createMode_ = false;
    QString selectedKey_;
    QString selectedColor_;
    SmoothButtonFilter* btnFilter_ = nullptr;
    QLabel* titleLbl_ = nullptr;
    QLabel* iconHintLbl_ = nullptr;
    QLabel* colorHintLbl_ = nullptr;
    QLabel* emojiHintLbl_ = nullptr;
    QLineEdit* nameEdit_ = nullptr;
    QLineEdit* emojiEdit_ = nullptr;
    QPushButton* customColorBtn_ = nullptr;
    QPushButton* clearIconBtn_ = nullptr;
    QPushButton* okBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
    QList<QPushButton*> iconButtons_;
    QList<QPushButton*> colorButtons_;
    QList<QPushButton*> emojiButtons_;
};

} // namespace lumina
