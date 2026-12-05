#include "FaceRecognizer.h"

#if defined(_WIN32) && defined(__has_include)
#if __has_include(<winrt/Windows.Media.FaceAnalysis.h>)
#define LUMINA_HAS_WINRT_FACE 1
#include <unknwn.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.FaceAnalysis.h>
#include <winrt/Windows.Storage.Streams.h>
#pragma comment(lib, "windowsapp.lib")
#endif
#endif

#include <QBuffer>
#include <QRect>
#include <QRectF>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace lumina {

namespace {

// 256 (16x16 DoG inner luminance) + 200 (5x5x8 Sobel HOG) + 192 (8x8x3 illumination-normalized RGB structure) = 648 floats
constexpr int kDescFloats = 16 * 16 + 5 * 5 * 8 + 8 * 8 * 3;

void l2NormalizeRange(std::vector<float>& vec, int start, int count, float scaleWeight) {
    double sq = 0.0;
    for (int i = 0; i < count; ++i) {
        const float v = vec[static_cast<size_t>(start + i)];
        sq += static_cast<double>(v) * v;
    }
    const float inv = scaleWeight / static_cast<float>(std::sqrt(std::max(sq, 1e-8)));
    for (int i = 0; i < count; ++i) {
        vec[static_cast<size_t>(start + i)] *= inv;
    }
}

void computeSingleSideFeatures(const QImage& coreRgb, std::vector<float>& outVec) {
    outVec.assign(kDescFloats, 0.0f);

    // 1. 16x16 Difference-of-Gaussians (DoG) illumination-invariant luminance structure (256 floats)
    const QImage img16 = coreRgb.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB888);
    const QImage blur16 = coreRgb.scaled(4, 4, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB888);

    double sumL = 0.0;
    for (int y = 0; y < 16; ++y) {
        const uchar* row = img16.constScanLine(y);
        const uchar* brow = blur16.constScanLine(y);
        for (int x = 0; x < 16; ++x) {
            const float l1 = (0.299f * row[x * 3] + 0.587f * row[x * 3 + 1] + 0.114f * row[x * 3 + 2]) / 255.0f;
            const float l2 = (0.299f * brow[x * 3] + 0.587f * brow[x * 3 + 1] + 0.114f * brow[x * 3 + 2]) / 255.0f;
            const float val = (l1 - l2) * 0.68f + (l1 - 0.5f) * 0.32f;
            outVec[static_cast<size_t>(y * 16 + x)] = val;
            sumL += val;
        }
    }
    const float meanL = static_cast<float>(sumL / 256.0);
    for (int i = 0; i < 256; ++i) {
        outVec[static_cast<size_t>(i)] -= meanL;
    }
    l2NormalizeRange(outVec, 0, 256, 1.0f);

    // 2. 5x5 Spatial Sobel Gradient Orientation Histogram (HOG, 8 signed bins = 200 floats)
    const QImage img40 = coreRgb.scaled(40, 40, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_Grayscale8);
    constexpr double kPi = 3.14159265358979323846;
    for (int y = 1; y < 39; ++y) {
        const uchar* prev = img40.constScanLine(y - 1);
        const uchar* curr = img40.constScanLine(y);
        const uchar* next = img40.constScanLine(y + 1);
        const int cy = std::clamp(y / 8, 0, 4);
        for (int x = 1; x < 39; ++x) {
            const float gx = (-prev[x - 1] + prev[x + 1]
                              - 2.0f * curr[x - 1] + 2.0f * curr[x + 1]
                              - next[x - 1] + next[x + 1]) / 255.0f;
            const float gy = (-prev[x - 1] - 2.0f * prev[x] - prev[x + 1]
                              + next[x - 1] + 2.0f * next[x] + next[x + 1]) / 255.0f;
            const float mag = std::sqrt(gx * gx + gy * gy);
            if (mag < 1e-4f) continue;
            double ang = std::atan2(static_cast<double>(gy), static_cast<double>(gx));
            if (ang < 0.0) ang += 2.0 * kPi;
            const int bin = std::clamp(static_cast<int>(std::floor(ang / (2.0 * kPi) * 8.0)), 0, 7);
            const int cx = std::clamp(x / 8, 0, 4);
            outVec[static_cast<size_t>(256 + (cy * 5 + cx) * 8 + bin)] += mag;
        }
    }
    l2NormalizeRange(outVec, 256, 200, 0.95f);

    // 3. 8x8 Spatial Color & Skin/Beard/Brow Contrast Structure (192 floats)
    // Distinguishes facial hair/jaw tone, lip/cheek color, skin tone & glasses contrast
    const QImage img8 = coreRgb.scaled(8, 8, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_RGB888);
    int offset = 256 + 200;
    double mr = 0.0, mg = 0.0, mb = 0.0;
    for (int y = 0; y < 8; ++y) {
        const uchar* row = img8.constScanLine(y);
        for (int x = 0; x < 8; ++x) {
            mr += row[x * 3] / 255.0;
            mg += row[x * 3 + 1] / 255.0;
            mb += row[x * 3 + 2] / 255.0;
        }
    }
    mr /= 64.0;
    mg /= 64.0;
    mb /= 64.0;
    for (int y = 0; y < 8; ++y) {
        const uchar* row = img8.constScanLine(y);
        for (int x = 0; x < 8; ++x) {
            const float r = row[x * 3] / 255.0f;
            const float g = row[x * 3 + 1] / 255.0f;
            const float b = row[x * 3 + 2] / 255.0f;
            const float sum = std::max(0.06f, r + g + b);
            // Combine local zero-centered brightness deviation + chromatic ratio
            outVec[static_cast<size_t>(offset++)] = (r - static_cast<float>(mr)) * 0.65f + (r / sum - 0.333f) * 0.9f;
            outVec[static_cast<size_t>(offset++)] = (g - static_cast<float>(mg)) * 0.65f + (g / sum - 0.333f) * 0.9f;
            outVec[static_cast<size_t>(offset++)] = (b - static_cast<float>(mb)) * 0.65f + (b / sum - 0.333f) * 0.9f;
        }
    }
    l2NormalizeRange(outVec, 256 + 200, 192, 0.72f);
}

QByteArray extractFaceDescriptor(const QImage& cropRgb) {
    if (cropRgb.isNull() || cropRgb.width() < 8 || cropRgb.height() < 8) return {};

    // Focus tightly on inner face core (brows, eyes, nose, jaw/beard, mouth) to exclude hair/background
    const int cw = cropRgb.width();
    const int ch = cropRgb.height();
    const QRect innerRect(
        static_cast<int>(std::floor(cw * 0.14)),
        static_cast<int>(std::floor(ch * 0.14)),
        std::max(8, static_cast<int>(std::round(cw * 0.72))),
        std::max(8, static_cast<int>(std::round(ch * 0.75)))
    );
    const QImage coreRgb = cropRgb.copy(innerRect.intersected(QRect(0, 0, cw, ch)));
    if (coreRgb.isNull()) return {};

    std::vector<float> origVec;
    std::vector<float> flipVec;
    computeSingleSideFeatures(coreRgb, origVec);
    computeSingleSideFeatures(coreRgb.mirrored(true, false), flipVec);

    // Gentle mirror blend preserves facial asymmetry while helping moderate 3/4 turns
    std::vector<float> vec(kDescFloats, 0.0f);
    double normSq = 0.0;
    for (int i = 0; i < kDescFloats; ++i) {
        const float v = origVec[static_cast<size_t>(i)] * 0.85f + flipVec[static_cast<size_t>(i)] * 0.15f;
        vec[static_cast<size_t>(i)] = v;
        normSq += static_cast<double>(v) * v;
    }
    const float norm = static_cast<float>(std::sqrt(std::max(normSq, 1e-8)));
    for (float& v : vec) {
        v /= norm;
    }

    QByteArray out(static_cast<int>(vec.size() * sizeof(float)), Qt::Uninitialized);
    std::memcpy(out.data(), vec.data(), static_cast<size_t>(out.size()));
    return out;
}

QByteArray encodeThumbPng(const QImage& src, const QRectF& normBox) {
    if (src.isNull()) return {};
    const int sw = src.width();
    const int sh = src.height();
    // Expand crop by ~22% around the face for Picasa-style portrait framing
    const double padW = normBox.width() * 0.22;
    const double padH = normBox.height() * 0.24;
    const int rx = std::clamp(static_cast<int>(std::floor((normBox.x() - padW) * sw)), 0, std::max(0, sw - 1));
    const int ry = std::clamp(static_cast<int>(std::floor((normBox.y() - padH) * sh)), 0, std::max(0, sh - 1));
    const int rr = std::clamp(static_cast<int>(std::ceil((normBox.right() + padW) * sw)), rx + 1, sw);
    const int rb = std::clamp(static_cast<int>(std::ceil((normBox.bottom() + padH) * sh)), ry + 1, sh);

    const QImage cropped = src.copy(QRect(rx, ry, rr - rx, rb - ry));
    if (cropped.isNull()) return {};

    // Center square crop
    const int side = std::min(cropped.width(), cropped.height());
    const QImage sq = cropped.copy((cropped.width() - side) / 2, (cropped.height() - side) / 2, side, side)
                          .scaled(96, 96, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    sq.save(&buf, "PNG");
    return bytes;
}

QList<QRectF> detectWinRtFaceBoxes(const QImage& img) {
    QList<QRectF> boxes;
#ifdef LUMINA_HAS_WINRT_FACE
    try {
        try {
            winrt::init_apartment();
        } catch (const winrt::hresult_error&) {
            // Apartment already initialized by caller/thread pool with a different model — safe to continue
        }

        if (!winrt::Windows::Media::FaceAnalysis::FaceDetector::IsSupported()) {
            return boxes;
        }

        QImage work = img;
        const int maxDim = std::max(work.width(), work.height());
        if (maxDim > 1024) {
            work = work.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        const QImage gray = work.convertToFormat(QImage::Format_Grayscale8);
        const int w = gray.width();
        const int h = gray.height();
        if (w < 32 || h < 32) return boxes;

        std::vector<uint8_t> tightBytes(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (int y = 0; y < h; ++y) {
            std::memcpy(tightBytes.data() + static_cast<size_t>(y) * static_cast<size_t>(w),
                        gray.constScanLine(y),
                        static_cast<size_t>(w));
        }

        winrt::Windows::Storage::Streams::DataWriter writer;
        writer.WriteBytes(winrt::array_view<const uint8_t>(tightBytes.data(), static_cast<uint32_t>(tightBytes.size())));
        auto ibuf = writer.DetachBuffer();

        auto sb = winrt::Windows::Graphics::Imaging::SoftwareBitmap::CreateCopyFromBuffer(
            ibuf,
            winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Gray8,
            w, h);

        auto detector = winrt::Windows::Media::FaceAnalysis::FaceDetector::CreateAsync().get();
        auto detected = detector.DetectFacesAsync(sb).get();
        for (const auto& f : detected) {
            const auto b = f.FaceBox();
            if (b.Width < 16 || b.Height < 16) continue;
            const double nx = std::clamp(static_cast<double>(b.X) / w, 0.0, 1.0);
            const double ny = std::clamp(static_cast<double>(b.Y) / h, 0.0, 1.0);
            const double nw = std::clamp(static_cast<double>(b.Width) / w, 0.01, 1.0 - nx);
            const double nh = std::clamp(static_cast<double>(b.Height) / h, 0.01, 1.0 - ny);
            boxes.append(QRectF(nx, ny, nw, nh));
        }
    } catch (...) {
        boxes.clear();
    }
#else
    Q_UNUSED(img);
#endif
    return boxes;
}

} // namespace

QByteArray FaceRecognizer::extractDescriptorFromPortraitThumb(const QByteArray& thumbPng) {
    if (thumbPng.isEmpty()) return {};
    QImage img;
    if (!img.loadFromData(thumbPng, "PNG") || img.isNull()) return {};
    // Portrait thumb adds ~22% padding around tight face box, so center 68% recovers the tight box
    const int w = img.width();
    const int h = img.height();
    const QRect tight(
        static_cast<int>(std::floor(w * 0.16)),
        static_cast<int>(std::floor(h * 0.16)),
        std::max(12, static_cast<int>(std::round(w * 0.68))),
        std::max(12, static_cast<int>(std::round(h * 0.68)))
    );
    return extractFaceDescriptor(img.copy(tight.intersected(QRect(0, 0, w, h))).convertToFormat(QImage::Format_RGB888));
}

QList<DetectedFace> FaceRecognizer::detectFaces(const QImage& sourceImage) {
    QList<DetectedFace> out;
    if (sourceImage.isNull() || sourceImage.width() < 48 || sourceImage.height() < 48) {
        return out;
    }

    const QList<QRectF> normBoxes = detectWinRtFaceBoxes(sourceImage);
    if (normBoxes.isEmpty()) {
        return out;
    }

    const QImage rgbSrc = sourceImage.convertToFormat(QImage::Format_RGB888);
    const int sw = rgbSrc.width();
    const int sh = rgbSrc.height();

    for (const QRectF& nb : normBoxes) {
        const QRect pxRect(
            std::clamp(static_cast<int>(std::floor(nb.x() * sw)), 0, sw - 1),
            std::clamp(static_cast<int>(std::floor(nb.y() * sh)), 0, sh - 1),
            std::max(8, static_cast<int>(std::round(nb.width() * sw))),
            std::max(8, static_cast<int>(std::round(nb.height() * sh)))
        );
        const QImage tightCrop = rgbSrc.copy(pxRect.intersected(QRect(0, 0, sw, sh)));
        if (tightCrop.isNull()) continue;

        DetectedFace df;
        df.normX = nb.x();
        df.normY = nb.y();
        df.normW = nb.width();
        df.normH = nb.height();
        df.descriptor = extractFaceDescriptor(tightCrop);
        df.thumbPng = encodeThumbPng(sourceImage, nb);
        if (!df.descriptor.isEmpty() && !df.thumbPng.isEmpty()) {
            out.append(std::move(df));
        }
    }
    return out;
}

double FaceRecognizer::cosineSimilarity(const QByteArray& descA, const QByteArray& descB) {
    if (descA.isEmpty() || descA.size() != descB.size() || (descA.size() % static_cast<int>(sizeof(float))) != 0) {
        return -1.0;
    }
    const int n = descA.size() / static_cast<int>(sizeof(float));
    const auto* a = reinterpret_cast<const float*>(descA.constData());
    const auto* b = reinterpret_cast<const float*>(descB.constData());
    double dot = 0.0;
    double na = 0.0;
    double nb = 0.0;
    for (int i = 0; i < n; ++i) {
        dot += static_cast<double>(a[i]) * b[i];
        na += static_cast<double>(a[i]) * a[i];
        nb += static_cast<double>(b[i]) * b[i];
    }
    if (na <= 1e-9 || nb <= 1e-9) return -1.0;
    return dot / std::sqrt(na * nb);
}

QByteArray FaceRecognizer::mergeCentroids(const QByteArray& currentCentroid,
                                          int existingCount,
                                          const QByteArray& newDescriptor) {
    if (currentCentroid.isEmpty() || existingCount <= 0) return newDescriptor;
    if (newDescriptor.isEmpty() || currentCentroid.size() != newDescriptor.size()) return currentCentroid;

    const int n = currentCentroid.size() / static_cast<int>(sizeof(float));
    const auto* c = reinterpret_cast<const float*>(currentCentroid.constData());
    const auto* d = reinterpret_cast<const float*>(newDescriptor.constData());

    std::vector<float> avg(static_cast<size_t>(n));
    const float wC = static_cast<float>(existingCount);
    const float invTotal = 1.0f / (wC + 1.0f);
    double normSq = 0.0;
    for (int i = 0; i < n; ++i) {
        avg[static_cast<size_t>(i)] = (c[i] * wC + d[i]) * invTotal;
        normSq += static_cast<double>(avg[static_cast<size_t>(i)]) * avg[static_cast<size_t>(i)];
    }
    const float norm = static_cast<float>(std::sqrt(std::max(normSq, 1e-8)));
    for (float& v : avg) v /= norm;

    QByteArray out(currentCentroid.size(), Qt::Uninitialized);
    std::memcpy(out.data(), avg.data(), static_cast<size_t>(out.size()));
    return out;
}

} // namespace lumina
