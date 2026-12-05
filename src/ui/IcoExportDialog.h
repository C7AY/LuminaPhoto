#pragma once

#include "../core/AppSettings.h"
#include "SmoothUi.h"

#include <QCheckBox>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStringList>
#include <QStyle>
#include <QStyleOptionButton>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>

namespace lumina {

class IcoSizeCheckBox : public QCheckBox {
public:
    explicit IcoSizeCheckBox(const QString& text, QWidget* parent = nullptr)
        : QCheckBox(text, parent) {}

protected:
    void paintEvent(QPaintEvent* event) override {
        QCheckBox::paintEvent(event);
        if (!isChecked()) return;

        QStyleOptionButton opt;
        initStyleOption(&opt);
        const QRect ind = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, this);
        if (!ind.isValid()) return;

        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(Qt::white, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath mark;
        mark.moveTo(ind.left() + ind.width() * 0.24, ind.top() + ind.height() * 0.53);
        mark.lineTo(ind.left() + ind.width() * 0.44, ind.top() + ind.height() * 0.73);
        mark.lineTo(ind.left() + ind.width() * 0.78, ind.top() + ind.height() * 0.30);
        p.drawPath(mark);
    }
};

class IcoExportDialog : public QDialog {
public:
    explicit IcoExportDialog(const QImage& previewImage, QWidget* parent = nullptr)
        : QDialog(parent) {
        setWindowIcon(QIcon(QStringLiteral(":/icons/lumina.png")));
        setModal(true);
        setFixedWidth(490);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(12);

        headerLbl_ = new QLabel(this);
        subLbl_ = new QLabel(this);
        subLbl_->setWordWrap(true);
        root->addWidget(headerLbl_);
        root->addWidget(subLbl_);

        // Preview + Alpha badge row
        previewBox_ = new QWidget(this);
        previewBox_->setObjectName(QStringLiteral("icoPreviewBox"));
        auto* previewLay = new QHBoxLayout(previewBox_);
        previewLay->setContentsMargins(12, 10, 12, 10);
        previewLay->setSpacing(12);

        previewThumbLbl_ = new QLabel(previewBox_);
        previewThumbLbl_->setFixedSize(64, 64);
        previewThumbLbl_->setAlignment(Qt::AlignCenter);
        previewThumbLbl_->setPixmap(makeCheckerPreview(previewImage, 64));

        auto* infoCol = new QVBoxLayout();
        infoCol->setSpacing(4);
        dimInfoLbl_ = new QLabel(previewBox_);
        alphaInfoLbl_ = new QLabel(previewBox_);
        alphaInfoLbl_->setWordWrap(true);
        const bool hasAlpha = !previewImage.isNull() && previewImage.hasAlphaChannel();
        dimInfoLbl_->setText(
            !previewImage.isNull()
                ? trUi(QString("Исходный размер: %1 × %2 px").arg(previewImage.width()).arg(previewImage.height()),
                       QString("Source size: %1 × %2 px").arg(previewImage.width()).arg(previewImage.height()))
                : QString());
        alphaInfoLbl_->setText(
            hasAlpha
                ? trUi(QStringLiteral("Альфа-канал (прозрачность) будет сохранён во всех выбранных размерах."),
                       QStringLiteral("Alpha channel (transparency) will be preserved across all selected sizes."))
                : trUi(QStringLiteral("Непрозрачное изображение (будет вписано в квадрат с прозрачными полями при необходимости)."),
                       QStringLiteral("Opaque image (fitted cleanly into square icon frames with transparent margins if needed).")));
        infoCol->addWidget(dimInfoLbl_);
        infoCol->addWidget(alphaInfoLbl_);
        infoCol->addStretch();

        previewLay->addWidget(previewThumbLbl_);
        previewLay->addLayout(infoCol, 1);
        root->addWidget(previewBox_);

        sizesTitleLbl_ = new QLabel(this);
        root->addWidget(sizesTitleLbl_);

        // 2x3 Grid of icon resolutions: 16x16 .. 256x256
        auto* grid = new QGridLayout();
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(8);
        static constexpr int kAvailableSizes[6] = {16, 32, 48, 64, 128, 256};

        const QList<int> savedSizes = loadSavedSizes();
        for (int i = 0; i < 6; ++i) {
            const int sz = kAvailableSizes[i];
            auto* cb = new IcoSizeCheckBox(QString("%1 × %1 px").arg(sz), this);
            cb->setCursor(Qt::PointingHandCursor);
            cb->setFocusPolicy(Qt::NoFocus);
            cb->setProperty("icoSize", sz);
            cb->setChecked(savedSizes.contains(sz));
            connect(cb, &QCheckBox::toggled, this, [this]() { updateSelectionSummary(); });
            sizeChecks_.append(cb);
            grid->addWidget(cb, i / 3, i % 3);
        }
        root->addLayout(grid);

        // Quick preset buttons (Select All / Standard / Only 256 / Deselect All)
        auto* presetRow = new QHBoxLayout();
        presetRow->setSpacing(6);
        presetAllBtn_ = new QPushButton(this);
        presetStdBtn_ = new QPushButton(this);
        preset256Btn_ = new QPushButton(this);
        presetClearBtn_ = new QPushButton(this);
        for (QPushButton* b : {presetAllBtn_, presetStdBtn_, preset256Btn_, presetClearBtn_}) {
            b->setFixedHeight(28);
            b->setCursor(Qt::PointingHandCursor);
            b->setFocusPolicy(Qt::NoFocus);
            presetRow->addWidget(b);
        }
        presetRow->addStretch();
        root->addLayout(presetRow);

        // Output packaging mode: Single multi-size .ico vs Separate .ico per resolution
        modeBox_ = new QWidget(this);
        modeBox_->setObjectName(QStringLiteral("icoModeBox"));
        auto* modeLay = new QVBoxLayout(modeBox_);
        modeLay->setContentsMargins(12, 10, 12, 10);
        modeLay->setSpacing(6);

        modeTitleLbl_ = new QLabel(modeBox_);
        singleFileRadio_ = new QRadioButton(modeBox_);
        separateFilesRadio_ = new QRadioButton(modeBox_);
        singleFileRadio_->setCursor(Qt::PointingHandCursor);
        separateFilesRadio_->setCursor(Qt::PointingHandCursor);
        singleFileRadio_->setFocusPolicy(Qt::NoFocus);
        separateFilesRadio_->setFocusPolicy(Qt::NoFocus);

        const bool prefSeparate = loadSeparateMode();
        separateFilesRadio_->setChecked(prefSeparate);
        singleFileRadio_->setChecked(!prefSeparate);

        modeLay->addWidget(modeTitleLbl_);
        modeLay->addWidget(singleFileRadio_);
        modeLay->addWidget(separateFilesRadio_);
        root->addWidget(modeBox_);

        summaryLbl_ = new QLabel(this);
        summaryLbl_->setWordWrap(true);
        root->addWidget(summaryLbl_);

        auto* btnRow = new QHBoxLayout();
        btnRow->setSpacing(8);
        btnRow->addStretch();
        cancelBtn_ = new QPushButton(this);
        cancelBtn_->setFixedHeight(34);
        cancelBtn_->setMinimumWidth(96);
        cancelBtn_->setFocusPolicy(Qt::NoFocus);

        exportBtn_ = new QPushButton(this);
        exportBtn_->setObjectName(QStringLiteral("primaryBtn"));
        exportBtn_->setFixedHeight(34);
        exportBtn_->setMinimumWidth(134);
        exportBtn_->setFocusPolicy(Qt::NoFocus);
        btnRow->addWidget(cancelBtn_);
        btnRow->addWidget(exportBtn_);
        root->addLayout(btnRow);

        btnFilter_ = installSmoothButtons(this, AppSettings::instance().effectiveDarkTheme());

        connect(presetAllBtn_, &QPushButton::clicked, this, [this]() {
            applyPreset({16, 32, 48, 64, 128, 256});
        });
        connect(presetStdBtn_, &QPushButton::clicked, this, [this]() {
            applyPreset({16, 32, 48, 256});
        });
        connect(preset256Btn_, &QPushButton::clicked, this, [this]() {
            applyPreset({256});
        });
        connect(presetClearBtn_, &QPushButton::clicked, this, [this]() {
            applyPreset({});
        });
        connect(singleFileRadio_, &QRadioButton::toggled, this, [this]() {
            updateSelectionSummary();
        });
        connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
        connect(exportBtn_, &QPushButton::clicked, this, [this]() {
            savePreferences();
            accept();
        });

        retranslate();
        applyStyle();
        updateSelectionSummary();
    }

    QList<int> selectedSizes() const {
        QList<int> out;
        for (const QCheckBox* cb : sizeChecks_) {
            if (cb && cb->isChecked()) {
                out.append(cb->property("icoSize").toInt());
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    bool separateFilesPerSize() const {
        return separateFilesRadio_ && separateFilesRadio_->isChecked();
    }

private:
    static QPixmap makeCheckerPreview(const QImage& src, int boxPx) {
        QPixmap pm(boxPx, boxPx);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        constexpr int cell = 8;
        for (int y = 0; y < boxPx; y += cell) {
            for (int x = 0; x < boxPx; x += cell) {
                const bool alt = (((x / cell) + (y / cell)) & 1) == 0;
                p.fillRect(x, y, cell, cell, alt ? QColor(0xD4, 0xD4, 0xD8) : QColor(0x94, 0x99, 0xA6));
            }
        }
        if (!src.isNull()) {
            const QSize fit = src.size().scaled(boxPx - 6, boxPx - 6, Qt::KeepAspectRatio);
            const QRect dst((boxPx - fit.width()) / 2, (boxPx - fit.height()) / 2, fit.width(), fit.height());
            p.drawImage(dst, src);
        }
        return pm;
    }

    static QList<int> loadSavedSizes() {
        QSettings st(QStringLiteral("Lumina"), QStringLiteral("LuminaPhoto"));
        const QStringList raw = st.value(QStringLiteral("export/icoSizes")).toStringList();
        QList<int> res;
        for (const QString& s : raw) {
            bool ok = false;
            const int v = s.toInt(&ok);
            if (ok && (v == 16 || v == 32 || v == 48 || v == 64 || v == 128 || v == 256)) {
                if (!res.contains(v)) res.append(v);
            }
        }
        if (res.isEmpty()) {
            res = {16, 32, 48, 64, 128, 256};
        }
        return res;
    }

    static bool loadSeparateMode() {
        QSettings st(QStringLiteral("Lumina"), QStringLiteral("LuminaPhoto"));
        return st.value(QStringLiteral("export/icoSeparateFiles"), false).toBool();
    }

    void savePreferences() const {
        QStringList raw;
        for (int sz : selectedSizes()) {
            raw.append(QString::number(sz));
        }
        QSettings st(QStringLiteral("Lumina"), QStringLiteral("LuminaPhoto"));
        st.setValue(QStringLiteral("export/icoSizes"), raw);
        st.setValue(QStringLiteral("export/icoSeparateFiles"), separateFilesPerSize());
    }

    void applyPreset(const QList<int>& sizes) {
        for (QCheckBox* cb : sizeChecks_) {
            if (!cb) continue;
            cb->setChecked(sizes.contains(cb->property("icoSize").toInt()));
        }
        updateSelectionSummary();
    }

    void updateSelectionSummary() {
        const QList<int> chosen = selectedSizes();
        exportBtn_->setEnabled(!chosen.isEmpty());
        if (chosen.isEmpty()) {
            summaryLbl_->setText(trUi(QStringLiteral("Выберите хотя бы одно разрешение."),
                                      QStringLiteral("Select at least one icon size.")));
            return;
        }
        QStringList labels;
        for (int sz : chosen) {
            labels.append(QString("%1×%1").arg(sz));
        }
        if (separateFilesPerSize() && chosen.size() > 1) {
            summaryLbl_->setText(
                trUi(QString("Будет сохранено отдельных .ico файлов (%1): %2")
                         .arg(chosen.size())
                         .arg(labels.join(", ")),
                     QString("Will export %1 separate .ico files: %2")
                         .arg(chosen.size())
                         .arg(labels.join(", "))));
        } else if (chosen.size() == 1) {
            summaryLbl_->setText(
                trUi(QString("Будет сохранён .ico файл размером %1 px.").arg(labels.first()),
                     QString("Will export an .ico file at %1 px.").arg(labels.first())));
        } else {
            summaryLbl_->setText(
                trUi(QString("В мульти-ICO файл войдут все выбранные размеры (%1): %2")
                         .arg(chosen.size())
                         .arg(labels.join(", ")),
                     QString("Multi-size .ico will embed %1 sizes: %2")
                         .arg(chosen.size())
                         .arg(labels.join(", "))));
        }
    }

    void retranslate() {
        setWindowTitle(trUi(QStringLiteral("Экспорт в ICO — Lumina Photo"), QStringLiteral("Export to ICO — Lumina Photo")));
        headerLbl_->setText(trUi(QStringLiteral("Параметры иконки Windows (.ico)"), QStringLiteral("Windows Icon (.ico) Options")));
        subLbl_->setText(trUi(QStringLiteral("Выберите нужные разрешения и способ сохранения."),
                              QStringLiteral("Select icon resolutions and packaging mode.")));
        sizesTitleLbl_->setText(trUi(QStringLiteral("Разрешения иконки:"), QStringLiteral("Icon resolutions:")));
        presetAllBtn_->setText(trUi(QStringLiteral("Выбрать все"), QStringLiteral("Select all")));
        presetStdBtn_->setText(trUi(QStringLiteral("Стандарт (16–48, 256)"), QStringLiteral("Standard (16–48, 256)")));
        preset256Btn_->setText(trUi(QStringLiteral("Только 256×256"), QStringLiteral("Only 256×256")));
        presetClearBtn_->setText(trUi(QStringLiteral("Снять выбор"), QStringLiteral("Deselect all")));
        modeTitleLbl_->setText(trUi(QStringLiteral("Формат сохранения:"), QStringLiteral("Output files:")));
        singleFileRadio_->setText(trUi(
            QStringLiteral("Один мульти-ICO файл (все размеры внутри одного .ico)"),
            QStringLiteral("Single multi-size .ico file (all sizes inside one .ico)")));
        separateFilesRadio_->setText(trUi(
            QStringLiteral("Отдельный .ico файл для каждого размера (_16x16.ico, _32x32.ico...)"),
            QStringLiteral("Separate .ico file per size (_16x16.ico, _32x32.ico...)")));
        cancelBtn_->setText(trUi(QStringLiteral("Отмена"), QStringLiteral("Cancel")));
        exportBtn_->setText(trUi(QStringLiteral("Сохранить ICO"), QStringLiteral("Save ICO")));
    }

    void applyStyle() {
        const bool dark = AppSettings::instance().effectiveDarkTheme();
        if (btnFilter_) btnFilter_->setDarkTheme(dark);

        if (dark) {
            setStyleSheet(QStringLiteral(
                "QDialog { background-color: #181920; color: #F1F5F9; }"
                "QWidget#icoPreviewBox, QWidget#icoModeBox { background-color: #1E212B; border: 1px solid #2E3342; border-radius: 10px; }"
                "QLabel { color: #E2E8F0; background: transparent; }"
                "QCheckBox { color: #F1F5F9; font-size: 12px; font-weight: 500; spacing: 7px; padding: 5px 7px; border-radius: 7px; background-color: #20232E; border: 1px solid #2D3242; }"
                "QCheckBox:hover { border-color: #A855F7; }"
                "QCheckBox::indicator { width: 16px; height: 16px; border-radius: 4px; border: 1px solid #64748B; background-color: #14161D; }"
                "QCheckBox::indicator:checked { background-color: #A855F7; border-color: #C084FC; }"
                "QRadioButton { color: #E2E8F0; font-size: 11px; spacing: 7px; background: transparent; }"
                "QRadioButton::indicator { width: 14px; height: 14px; border-radius: 8px; border: 1.5px solid #64748B; background-color: #14161D; }"
                "QRadioButton::indicator:checked { background-color: #A855F7; border: 3px solid #E9D5FF; }"
                "QPushButton { background-color: #262936; color: #E2E8F0; border: 1px solid #35394A; border-radius: 8px; padding: 0px 10px; font-size: 11px; font-weight: 500; }"
                "QPushButton:hover { border-color: #A855F7; background-color: #2F3344; }"
                "QPushButton#primaryBtn { background-color: #A855F7; color: #FFFFFF; border: none; font-size: 12px; font-weight: 600; }"
                "QPushButton#primaryBtn:hover { background-color: #9333EA; }"
                "QPushButton#primaryBtn:disabled { background-color: #3F3F46; color: #94A3B8; }"
            ));
            headerLbl_->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #F8FAFC;"));
            subLbl_->setStyleSheet(QStringLiteral("font-size: 12px; color: #94A3B8;"));
            dimInfoLbl_->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: #F1F5F9;"));
            alphaInfoLbl_->setStyleSheet(QStringLiteral("font-size: 11px; color: #A7F3D0;"));
            sizesTitleLbl_->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: #CBD5E1;"));
            modeTitleLbl_->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; color: #CBD5E1;"));
            summaryLbl_->setStyleSheet(QStringLiteral("font-size: 11px; color: #C084FC;"));
        } else {
            setStyleSheet(QStringLiteral(
                "QDialog { background-color: #FFFFFF; color: #0F172A; }"
                "QWidget#icoPreviewBox, QWidget#icoModeBox { background-color: #F8FAFC; border: 1px solid #E2E8F0; border-radius: 10px; }"
                "QLabel { color: #1E293B; background: transparent; }"
                "QCheckBox { color: #0F172A; font-size: 12px; font-weight: 500; spacing: 7px; padding: 5px 7px; border-radius: 7px; background-color: #F8FAFC; border: 1px solid #E2E8F0; }"
                "QCheckBox:hover { border-color: #A855F7; }"
                "QCheckBox::indicator { width: 16px; height: 16px; border-radius: 4px; border: 1px solid #94A3B8; background-color: #FFFFFF; }"
                "QCheckBox::indicator:checked { background-color: #A855F7; border-color: #9333EA; }"
                "QRadioButton { color: #1E293B; font-size: 11px; spacing: 7px; background: transparent; }"
                "QRadioButton::indicator { width: 14px; height: 14px; border-radius: 8px; border: 1.5px solid #94A3B8; background-color: #FFFFFF; }"
                "QRadioButton::indicator:checked { background-color: #A855F7; border: 3px solid #F3E8FF; }"
                "QPushButton { background-color: #F1F5F9; color: #1E293B; border: 1px solid #CBD5E1; border-radius: 8px; padding: 0px 10px; font-size: 11px; font-weight: 500; }"
                "QPushButton:hover { border-color: #A855F7; background-color: #FAF5FF; }"
                "QPushButton#primaryBtn { background-color: #A855F7; color: #FFFFFF; border: none; font-size: 12px; font-weight: 600; }"
                "QPushButton#primaryBtn:hover { background-color: #9333EA; }"
                "QPushButton#primaryBtn:disabled { background-color: #E2E8F0; color: #94A3B8; }"
            ));
            headerLbl_->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #0F172A;"));
            subLbl_->setStyleSheet(QStringLiteral("font-size: 12px; color: #64748B;"));
            dimInfoLbl_->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: #0F172A;"));
            alphaInfoLbl_->setStyleSheet(QStringLiteral("font-size: 11px; color: #047857;"));
            sizesTitleLbl_->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: #334155;"));
            modeTitleLbl_->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; color: #334155;"));
            summaryLbl_->setStyleSheet(QStringLiteral("font-size: 11px; color: #7E22CE;"));
        }
    }

    SmoothButtonFilter* btnFilter_ = nullptr;
    QLabel* headerLbl_ = nullptr;
    QLabel* subLbl_ = nullptr;
    QWidget* previewBox_ = nullptr;
    QLabel* previewThumbLbl_ = nullptr;
    QLabel* dimInfoLbl_ = nullptr;
    QLabel* alphaInfoLbl_ = nullptr;
    QLabel* sizesTitleLbl_ = nullptr;
    QWidget* modeBox_ = nullptr;
    QLabel* modeTitleLbl_ = nullptr;
    QRadioButton* singleFileRadio_ = nullptr;
    QRadioButton* separateFilesRadio_ = nullptr;
    QLabel* summaryLbl_ = nullptr;
    QList<QCheckBox*> sizeChecks_;
    QPushButton* presetAllBtn_ = nullptr;
    QPushButton* presetStdBtn_ = nullptr;
    QPushButton* preset256Btn_ = nullptr;
    QPushButton* presetClearBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
    QPushButton* exportBtn_ = nullptr;
};

} // namespace lumina
