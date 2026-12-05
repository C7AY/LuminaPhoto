#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>

namespace lumina {

struct DetectedFace {
    double normX = 0.0;
    double normY = 0.0;
    double normW = 0.0;
    double normH = 0.0;
    QByteArray descriptor; // L2-normalized float vector bytes
    QByteArray thumbPng;   // 96x96 cropped portrait thumbnail PNG
};

class FaceRecognizer {
public:
    static QList<DetectedFace> detectFaces(const QImage& sourceImage);
    static QByteArray extractDescriptorFromPortraitThumb(const QByteArray& thumbPng);
    static double cosineSimilarity(const QByteArray& descA, const QByteArray& descB);
    static QByteArray mergeCentroids(const QByteArray& currentCentroid,
                                     int existingCount,
                                     const QByteArray& newDescriptor);
};

} // namespace lumina
