#pragma once

#include "FaceRecognizer.h"
#include "PhotoModels.h"
#include <QDateTime>
#include <QList>
#include <QPair>
#include <QSqlDatabase>
#include <QString>
#include <functional>

namespace lumina {

struct ScannedPhotoMeta {
    QString filePath;
    QString fileName;
    QString folderPath;
    int width = 0;
    int height = 0;
    qint64 fileSizeBytes = 0;
    QDateTime dateTaken;
};

class LibraryDatabase {
public:
    explicit LibraryDatabase();
    ~LibraryDatabase();

    bool initialize();

    // Thread-safe static helper: walks folder and reads ONLY fast image header dimensions (no full pixel decode)
    static QList<ScannedPhotoMeta> collectFolderImages(
        const QString& folderPath,
        const std::function<bool(int foundCount, const QString& currentFile)>& progressCb = {});

    // Single-transaction batch insert on main DB thread (< 20ms for 1000+ photos)
    int indexScannedBatch(const QString& rootFolder, const QList<ScannedPhotoMeta>& items);

    // Synchronous convenience wrapper (uses fast header scan + single transaction)
    int scanFolder(const QString& folderPath);
    PhotoRecord ensurePhotoIndexed(const QString& filePath);

    // Queries
    QList<PhotoRecord> queryPhotos(const QString& filterFolder = {},
                                     qint64 filterAlbumId = 0,
                                     bool onlyStarred = false,
                                     const QString& searchText = {},
                                     qint64 filterPersonId = 0);
    QList<FolderSummary> listFolders();
    QList<AlbumRecord> listAlbums();
    QPair<int, int> countCollectionStats();

    // Mutations
    bool setStarred(const QString& filePath, bool starred);
    bool setCaption(const QString& filePath, const QString& caption);
    bool setEdits(const QString& filePath, const PhotoEdits& edits);
    bool clearPhotoMetadata(const QString& filePath);

    qint64 createAlbum(const QString& name, const QString& iconKey = {}, const QString& iconColor = {});
    bool setAlbumIcon(qint64 albumId, const QString& iconKey, const QString& iconColor = {});
    bool addPhotoToAlbum(qint64 photoId, qint64 albumId);
    bool removePhotosFromAlbum(const QList<qint64>& photoIds, qint64 albumId);
    bool deleteAlbum(qint64 albumId);
    bool removePhotoFromLibrary(const QString& filePath);
    bool hasSubfoldersInLibrary(const QString& folderPath);
    QStringList removeFolderFromLibrary(const QString& folderPath, bool includeSubfolders = false);
    QList<QPair<qint64, QString>> listAllPhotoIdsAndPaths();
    QStringList removePhotosByIds(const QList<qint64>& ids);

    // Picasa-style People & Faces recognition & clustering
    QList<QPair<qint64, QString>> listUnscannedPhotos(int limit = 16);
    int countUnscannedPhotos();
    bool resetAllFacesAndScanFlags();
    bool markPhotoFacesScanned(qint64 photoId);
    int saveDetectedFacesForPhoto(qint64 photoId, const QList<DetectedFace>& detected);
    QList<PersonRecord> listPeople(bool includeHidden = false);
    QList<FaceRecord> listFacesForPerson(qint64 personId);
    QList<FaceRecord> listAllFaces(const QString& searchText = {});
    bool renamePerson(qint64 personId, const QString& newName);
    bool mergePeople(qint64 targetPersonId, qint64 sourcePersonId);
    int autoClusterPeople(double threshold = 0.76);
    bool rejectPersonMergePair(qint64 personIdA, qint64 personIdB);
    QList<PersonMergeSuggestion> listMergeSuggestions(double minSimilarity = 0.62, int maxCount = 24);
    QList<QPair<PersonRecord, double>> listMergeCandidatesFor(qint64 personId);
    bool removePhotosFromPerson(qint64 personId, const QList<qint64>& photoIds);
    qint64 movePhotosToPerson(qint64 fromPersonId,
                              const QList<qint64>& photoIds,
                              qint64 targetPersonId,
                              const QString& newPersonName = {});
    bool setPersonHidden(qint64 personId, bool hidden);
    bool deleteFace(qint64 faceId);

private:
    QSqlDatabase db_;
    PhotoRecord rowToPhoto(const class QSqlQuery& q) const;
};

} // namespace lumina
