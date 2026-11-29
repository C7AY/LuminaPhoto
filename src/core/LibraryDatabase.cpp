#include "LibraryDatabase.h"
#include "ImageLoader.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <algorithm>
#include <utility>

namespace lumina {

LibraryDatabase::LibraryDatabase() {}

LibraryDatabase::~LibraryDatabase() {
    if (db_.isOpen()) db_.close();
}

bool LibraryDatabase::initialize() {
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dataDir);
    const QString dbPath = dataDir + QStringLiteral("/lumina_library.db");

    if (QSqlDatabase::contains(QStringLiteral("lumina_conn"))) {
        db_ = QSqlDatabase::database(QStringLiteral("lumina_conn"));
    } else {
        db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("lumina_conn"));
        db_.setDatabaseName(dbPath);
    }

    if (!db_.open()) return false;

    QSqlQuery q(db_);
    q.exec(QStringLiteral("PRAGMA foreign_keys = ON;"));
    q.exec(QStringLiteral("PRAGMA journal_mode = WAL;"));
    q.exec(QStringLiteral("PRAGMA synchronous = NORMAL;"));

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS watched_folders ("
        "  folder_path TEXT PRIMARY KEY,"
        "  added_at TEXT NOT NULL"
        ");"
    ));

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS photos ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  file_path TEXT UNIQUE NOT NULL,"
        "  file_name TEXT NOT NULL,"
        "  folder_path TEXT NOT NULL,"
        "  caption TEXT DEFAULT '',"
        "  starred INTEGER DEFAULT 0,"
        "  width INTEGER DEFAULT 0,"
        "  height INTEGER DEFAULT 0,"
        "  file_size INTEGER DEFAULT 0,"
        "  date_taken TEXT NOT NULL,"
        "  camera TEXT DEFAULT '',"
        "  aperture TEXT DEFAULT '',"
        "  shutter TEXT DEFAULT '',"
        "  focal_length TEXT DEFAULT '',"
        "  iso INTEGER DEFAULT 0,"
        "  edits_json TEXT DEFAULT '{}',"
        "  faces_scanned INTEGER DEFAULT 0"
        ");"
    ));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_photos_folder ON photos(folder_path);"));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_photos_starred ON photos(starred);"));

    {
        bool hasFacesScanned = false;
        QSqlQuery info(db_);
        if (info.exec(QStringLiteral("PRAGMA table_info(photos)"))) {
            while (info.next()) {
                if (info.value(1).toString() == QLatin1String("faces_scanned")) {
                    hasFacesScanned = true;
                    break;
                }
            }
        }
        if (!hasFacesScanned) {
            q.exec(QStringLiteral("ALTER TABLE photos ADD COLUMN faces_scanned INTEGER DEFAULT 0;"));
        }
    }

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS albums ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name TEXT UNIQUE NOT NULL,"
        "  icon_key TEXT DEFAULT '',"
        "  icon_color TEXT DEFAULT '',"
        "  created_at TEXT NOT NULL"
        ");"
    ));

    {
        bool hasIconKey = false;
        bool hasIconColor = false;
        QSqlQuery info(db_);
        if (info.exec(QStringLiteral("PRAGMA table_info(albums)"))) {
            while (info.next()) {
                const QString col = info.value(1).toString();
                if (col == QLatin1String("icon_key")) hasIconKey = true;
                else if (col == QLatin1String("icon_color")) hasIconColor = true;
            }
        }
        if (!hasIconKey) {
            q.exec(QStringLiteral("ALTER TABLE albums ADD COLUMN icon_key TEXT DEFAULT '';"));
        }
        if (!hasIconColor) {
            q.exec(QStringLiteral("ALTER TABLE albums ADD COLUMN icon_color TEXT DEFAULT '';"));
        }
    }

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS album_photos ("
        "  album_id INTEGER NOT NULL REFERENCES albums(id) ON DELETE CASCADE,"
        "  photo_id INTEGER NOT NULL REFERENCES photos(id) ON DELETE CASCADE,"
        "  PRIMARY KEY (album_id, photo_id)"
        ");"
    ));

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS people ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name TEXT DEFAULT '',"
        "  centroid BLOB,"
        "  cover_face_id INTEGER DEFAULT 0,"
        "  hidden INTEGER DEFAULT 0,"
        "  created_at TEXT NOT NULL"
        ");"
    ));

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS faces ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  photo_id INTEGER NOT NULL REFERENCES photos(id) ON DELETE CASCADE,"
        "  person_id INTEGER REFERENCES people(id) ON DELETE SET NULL,"
        "  norm_x REAL DEFAULT 0,"
        "  norm_y REAL DEFAULT 0,"
        "  norm_w REAL DEFAULT 0,"
        "  norm_h REAL DEFAULT 0,"
        "  descriptor BLOB,"
        "  thumb_png BLOB"
        ");"
    ));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_faces_photo ON faces(photo_id);"));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_faces_person ON faces(person_id);"));

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS rejected_person_pairs ("
        "  person_a INTEGER NOT NULL,"
        "  person_b INTEGER NOT NULL,"
        "  PRIMARY KEY (person_a, person_b)"
        ");"
    ));

    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS app_meta ("
        "  key TEXT PRIMARY KEY,"
        "  value TEXT NOT NULL"
        ");"
    ));

    // One-time non-destructive upgrade to 648-float DoG+HOG+RGB face descriptors
    bool needsAlgoV3 = true;
    {
        QSqlQuery mv(db_);
        if (mv.exec(QStringLiteral("SELECT value FROM app_meta WHERE key = 'face_algo_version'")) && mv.next()) {
            if (mv.value(0).toInt() >= 3) {
                needsAlgoV3 = false;
            }
        }
    }
    if (needsAlgoV3) {
        db_.transaction();
        QList<QPair<qint64, QByteArray>> faceThumbs;
        {
            QSqlQuery qf(db_);
            if (qf.exec(QStringLiteral("SELECT id, thumb_png FROM faces WHERE thumb_png IS NOT NULL"))) {
                while (qf.next()) {
                    faceThumbs.append({qf.value(0).toLongLong(), qf.value(1).toByteArray()});
                }
            }
        }
        for (const auto& ft : faceThumbs) {
            const QByteArray newDesc = FaceRecognizer::extractDescriptorFromPortraitThumb(ft.second);
            if (!newDesc.isEmpty()) {
                QSqlQuery uf(db_);
                uf.prepare(QStringLiteral("UPDATE faces SET descriptor = :d WHERE id = :id"));
                uf.bindValue(":d", newDesc);
                uf.bindValue(":id", ft.first);
                uf.exec();
            }
        }

        // Recompute centroids for all people
        QList<qint64> pids;
        {
            QSqlQuery qp(db_);
            if (qp.exec(QStringLiteral("SELECT id FROM people"))) {
                while (qp.next()) pids.append(qp.value(0).toLongLong());
            }
        }
        for (qint64 pid : pids) {
            QByteArray centroid;
            int cnt = 0;
            QSqlQuery qd(db_);
            qd.prepare(QStringLiteral("SELECT descriptor FROM faces WHERE person_id = :pid"));
            qd.bindValue(":pid", pid);
            if (qd.exec()) {
                while (qd.next()) {
                    const QByteArray d = qd.value(0).toByteArray();
                    if (d.isEmpty()) continue;
                    centroid = FaceRecognizer::mergeCentroids(centroid, cnt, d);
                    ++cnt;
                }
            }
            QSqlQuery up(db_);
            up.prepare(QStringLiteral("UPDATE people SET centroid = :c WHERE id = :pid"));
            up.bindValue(":c", centroid);
            up.bindValue(":pid", pid);
            up.exec();
        }

        QSqlQuery sm(db_);
        sm.exec(QStringLiteral("INSERT OR REPLACE INTO app_meta (key, value) VALUES ('face_algo_version', '3')"));
        db_.commit();

        autoClusterPeople(0.76);
    }

    return true;
}

QList<ScannedPhotoMeta> LibraryDatabase::collectFolderImages(
    const QString& folderPath,
    const std::function<bool(int foundCount, const QString& currentFile)>& progressCb) {
    QList<ScannedPhotoMeta> out;
    const QString cleanRoot = QDir::toNativeSeparators(QFileInfo(folderPath).absoluteFilePath());
    QDirIterator it(cleanRoot, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        if (!ImageLoader::isSupportedFile(file)) continue;

        const QFileInfo fi(file);
        const QSize dims = ImageLoader::readHeaderDimensions(file);

        ScannedPhotoMeta meta;
        meta.filePath = QDir::toNativeSeparators(fi.absoluteFilePath());
        meta.fileName = fi.fileName();
        meta.folderPath = QDir::toNativeSeparators(fi.absolutePath());
        meta.width = std::max(0, dims.width());
        meta.height = std::max(0, dims.height());
        meta.fileSizeBytes = fi.size();
        meta.dateTaken = fi.lastModified();
        out.append(std::move(meta));

        if (progressCb) {
            if (!progressCb(out.size(), meta.fileName)) {
                break;
            }
        }
    }
    return out;
}

int LibraryDatabase::indexScannedBatch(const QString& rootFolder, const QList<ScannedPhotoMeta>& items) {
    const QString cleanRoot = QDir::toNativeSeparators(QFileInfo(rootFolder).absoluteFilePath());
    db_.transaction();

    QSqlQuery wf(db_);
    wf.prepare(QStringLiteral("INSERT OR IGNORE INTO watched_folders (folder_path, added_at) VALUES (:dir, :dt)"));
    wf.bindValue(":dir", cleanRoot);
    wf.bindValue(":dt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    wf.exec();

    QSqlQuery ins(db_);
    ins.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO photos "
        "(file_path, file_name, folder_path, width, height, file_size, date_taken) "
        "VALUES (:fp, :fn, :dir, :w, :h, :sz, :dt)"
    ));

    QSet<QString> seenDirs;
    const QString nowStr = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    for (const ScannedPhotoMeta& item : items) {
        ins.bindValue(":fp", item.filePath);
        ins.bindValue(":fn", item.fileName);
        ins.bindValue(":dir", item.folderPath);
        ins.bindValue(":w", item.width);
        ins.bindValue(":h", item.height);
        ins.bindValue(":sz", item.fileSizeBytes);
        ins.bindValue(":dt", item.dateTaken.toString(Qt::ISODate));
        ins.exec();
        seenDirs.insert(item.folderPath);
    }

    for (const QString& dir : seenDirs) {
        wf.bindValue(":dir", dir);
        wf.bindValue(":dt", nowStr);
        wf.exec();
    }

    db_.commit();
    return items.size();
}

PhotoRecord LibraryDatabase::ensurePhotoIndexed(const QString& filePath) {
    const QString cleanPath = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath());
    QSqlQuery check(db_);
    check.prepare(QStringLiteral("SELECT * FROM photos WHERE file_path = :fp"));
    check.bindValue(":fp", cleanPath);
    if (check.exec() && check.next()) {
        return rowToPhoto(check);
    }

    const QFileInfo fi(cleanPath);
    if (!fi.exists() || !fi.isFile()) {
        return PhotoRecord{};
    }
    const QSize dims = ImageLoader::readHeaderDimensions(cleanPath);
    const ExifMetadata meta = ImageLoader::readMetadata(cleanPath);

    QSqlQuery ins(db_);
    ins.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO photos "
        "(file_path, file_name, folder_path, width, height, file_size, date_taken, camera, aperture, shutter, focal_length, iso) "
        "VALUES (:fp, :fn, :dir, :w, :h, :sz, :dt, :cam, :ap, :sh, :fl, :iso)"
    ));
    ins.bindValue(":fp", cleanPath);
    ins.bindValue(":fn", fi.fileName());
    ins.bindValue(":dir", QDir::toNativeSeparators(fi.absolutePath()));
    ins.bindValue(":w", std::max(0, dims.width()));
    ins.bindValue(":h", std::max(0, dims.height()));
    ins.bindValue(":sz", fi.size());
    ins.bindValue(":dt", fi.lastModified().toString(Qt::ISODate));
    ins.bindValue(":cam", meta.camera);
    ins.bindValue(":ap", meta.aperture);
    ins.bindValue(":sh", meta.shutterSpeed);
    ins.bindValue(":fl", meta.focalLength);
    ins.bindValue(":iso", meta.iso);
    ins.exec();

    QSqlQuery wf(db_);
    wf.prepare(QStringLiteral("INSERT OR IGNORE INTO watched_folders (folder_path, added_at) VALUES (:dir, :dt)"));
    wf.bindValue(":dir", QDir::toNativeSeparators(fi.absolutePath()));
    wf.bindValue(":dt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    wf.exec();

    check.exec();
    if (check.next()) return rowToPhoto(check);
    return PhotoRecord{};
}

int LibraryDatabase::scanFolder(const QString& folderPath) {
    const QList<ScannedPhotoMeta> items = collectFolderImages(folderPath);
    return indexScannedBatch(folderPath, items);
}

QList<PhotoRecord> LibraryDatabase::queryPhotos(const QString& filterFolder,
                                                qint64 filterAlbumId,
                                                bool onlyStarred,
                                                const QString& searchText,
                                                qint64 filterPersonId) {
    QList<PhotoRecord> out;
    QString sql = QStringLiteral("SELECT DISTINCT p.* FROM photos p ");
    QStringList where;

    if (filterAlbumId > 0) {
        sql += QStringLiteral("INNER JOIN album_photos ap ON ap.photo_id = p.id ");
        where << QStringLiteral("ap.album_id = :aid");
    }
    if (filterPersonId > 0) {
        sql += QStringLiteral("INNER JOIN faces fc ON fc.photo_id = p.id ");
        where << QStringLiteral("fc.person_id = :pid");
    }
    if (!filterFolder.isEmpty()) {
        where << QStringLiteral("LOWER(p.folder_path) = LOWER(:dir)");
    }
    if (onlyStarred) {
        where << QStringLiteral("p.starred = 1");
    }
    if (!searchText.trimmed().isEmpty()) {
        where << QStringLiteral(
            "(p.file_name LIKE :q OR p.caption LIKE :q OR p.camera LIKE :q "
            "OR EXISTS (SELECT 1 FROM faces fs JOIN people pe ON pe.id = fs.person_id "
            "WHERE fs.photo_id = p.id AND pe.name <> '' AND pe.name LIKE :q))");
    }

    if (!where.isEmpty()) {
        sql += QStringLiteral("WHERE ") + where.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY p.date_taken DESC");

    QSqlQuery q(db_);
    q.prepare(sql);
    if (filterAlbumId > 0) q.bindValue(":aid", filterAlbumId);
    if (filterPersonId > 0) q.bindValue(":pid", filterPersonId);
    if (!filterFolder.isEmpty()) q.bindValue(":dir", QDir::toNativeSeparators(QFileInfo(filterFolder).absoluteFilePath()));
    if (!searchText.trimmed().isEmpty()) {
        q.bindValue(":q", QString("%%1%").arg(searchText.trimmed()));
    }

    if (q.exec()) {
        while (q.next()) {
            out.append(rowToPhoto(q));
        }
    }
    return out;
}

QList<FolderSummary> LibraryDatabase::listFolders() {
    QList<FolderSummary> out;
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral(
            "SELECT folder_path, COUNT(*) AS cnt, MIN(file_path) AS preview_fp "
            "FROM photos GROUP BY folder_path ORDER BY folder_path ASC"))) {
        while (q.next()) {
            FolderSummary fs;
            fs.folderPath = q.value(0).toString();
            fs.displayName = QFileInfo(fs.folderPath).fileName();
            if (fs.displayName.isEmpty()) fs.displayName = fs.folderPath;
            fs.photoCount = q.value(1).toInt();
            fs.previewFilePath = q.value(2).toString();
            out.append(fs);
        }
    }
    return out;
}

QList<AlbumRecord> LibraryDatabase::listAlbums() {
    QList<AlbumRecord> out;
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral(
            "SELECT a.id, a.name, COALESCE(a.icon_key, ''), COALESCE(a.icon_color, ''), COUNT(ap.photo_id) AS cnt, MIN(p.file_path) AS preview_fp "
            "FROM albums a "
            "LEFT JOIN album_photos ap ON ap.album_id = a.id "
            "LEFT JOIN photos p ON p.id = ap.photo_id "
            "GROUP BY a.id ORDER BY a.name ASC"))) {
        while (q.next()) {
            AlbumRecord rec;
            rec.id = q.value(0).toLongLong();
            rec.name = q.value(1).toString();
            rec.iconKey = q.value(2).toString();
            rec.iconColor = q.value(3).toString();
            rec.photoCount = q.value(4).toInt();
            rec.previewFilePath = q.value(5).toString();
            out.append(rec);
        }
    }
    return out;
}

QPair<int, int> LibraryDatabase::countCollectionStats() {
    int total = 0;
    int starred = 0;
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral("SELECT COUNT(*), COALESCE(SUM(CASE WHEN starred = 1 THEN 1 ELSE 0 END), 0) FROM photos")) && q.next()) {
        total = q.value(0).toInt();
        starred = q.value(1).toInt();
    }
    return {total, starred};
}

bool LibraryDatabase::setStarred(const QString& filePath, bool starred) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE photos SET starred = :s WHERE file_path = :fp"));
    q.bindValue(":s", starred ? 1 : 0);
    q.bindValue(":fp", QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()));
    return q.exec();
}

bool LibraryDatabase::setCaption(const QString& filePath, const QString& caption) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE photos SET caption = :c WHERE file_path = :fp"));
    q.bindValue(":c", caption);
    q.bindValue(":fp", QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()));
    return q.exec();
}

bool LibraryDatabase::setEdits(const QString& filePath, const PhotoEdits& edits) {
    const QByteArray rawJson = QJsonDocument(edits.toJson()).toJson(QJsonDocument::Compact);
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE photos SET edits_json = :ej WHERE file_path = :fp"));
    q.bindValue(":ej", QString::fromUtf8(rawJson));
    q.bindValue(":fp", QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()));
    return q.exec();
}

bool LibraryDatabase::clearPhotoMetadata(const QString& filePath) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "UPDATE photos SET camera = '', aperture = '', shutter = '', focal_length = '', iso = 0 WHERE file_path = :fp"));
    q.bindValue(":fp", QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()));
    return q.exec();
}

qint64 LibraryDatabase::createAlbum(const QString& name, const QString& iconKey, const QString& iconColor) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO albums (name, icon_key, icon_color, created_at) VALUES (:n, :ik, :ic, :dt)"));
    q.bindValue(":n", name.trimmed());
    q.bindValue(":ik", iconKey.trimmed());
    q.bindValue(":ic", iconColor.trimmed());
    q.bindValue(":dt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (!q.exec()) return 0;

    QSqlQuery sel(db_);
    sel.prepare(QStringLiteral("SELECT id FROM albums WHERE name = :n"));
    sel.bindValue(":n", name.trimmed());
    if (sel.exec() && sel.next()) return sel.value(0).toLongLong();
    return 0;
}

bool LibraryDatabase::setAlbumIcon(qint64 albumId, const QString& iconKey, const QString& iconColor) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE albums SET icon_key = :ik, icon_color = :ic WHERE id = :aid"));
    q.bindValue(":ik", iconKey.trimmed());
    q.bindValue(":ic", iconColor.trimmed());
    q.bindValue(":aid", albumId);
    return q.exec();
}

bool LibraryDatabase::addPhotoToAlbum(qint64 photoId, qint64 albumId) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO album_photos (album_id, photo_id) VALUES (:aid, :pid)"));
    q.bindValue(":aid", albumId);
    q.bindValue(":pid", photoId);
    return q.exec();
}

bool LibraryDatabase::removePhotosFromAlbum(const QList<qint64>& photoIds, qint64 albumId) {
    if (albumId <= 0 || photoIds.isEmpty()) return false;
    db_.transaction();
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("DELETE FROM album_photos WHERE album_id = :aid AND photo_id = :pid"));
    for (qint64 pid : photoIds) {
        if (pid <= 0) continue;
        q.bindValue(":aid", albumId);
        q.bindValue(":pid", pid);
        q.exec();
    }
    return db_.commit();
}

bool LibraryDatabase::deleteAlbum(qint64 albumId) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("DELETE FROM albums WHERE id = :aid"));
    q.bindValue(":aid", albumId);
    return q.exec();
}

bool LibraryDatabase::removePhotoFromLibrary(const QString& filePath) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("DELETE FROM photos WHERE LOWER(file_path) = LOWER(:fp)"));
    q.bindValue(":fp", QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()));
    return q.exec();
}

bool LibraryDatabase::hasSubfoldersInLibrary(const QString& folderPath) {
    QString clean = QDir::toNativeSeparators(QFileInfo(folderPath).absoluteFilePath());
    while (clean.endsWith(QLatin1Char('\\')) || clean.endsWith(QLatin1Char('/'))) {
        if (clean.size() <= 3 && clean.contains(QLatin1Char(':'))) break;
        clean.chop(1);
    }
    const QString sep = QString(QDir::separator());
    const QString prefix = clean.endsWith(sep) ? (clean + "%") : (clean + sep + "%");
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("SELECT 1 FROM photos WHERE LOWER(folder_path) LIKE LOWER(:pfx) LIMIT 1"));
    q.bindValue(":pfx", prefix);
    return q.exec() && q.next();
}

QStringList LibraryDatabase::removeFolderFromLibrary(const QString& folderPath, bool includeSubfolders) {
    QStringList removedPaths;
    QString clean = QDir::toNativeSeparators(QFileInfo(folderPath).absoluteFilePath());
    while (clean.endsWith(QLatin1Char('\\')) || clean.endsWith(QLatin1Char('/'))) {
        if (clean.size() <= 3 && clean.contains(QLatin1Char(':'))) break;
        clean.chop(1);
    }
    const QString sep = QString(QDir::separator());
    const QString prefix = clean.endsWith(sep) ? (clean + "%") : (clean + sep + "%");

    QSqlQuery sel(db_);
    if (includeSubfolders) {
        sel.prepare(QStringLiteral(
            "SELECT file_path FROM photos WHERE LOWER(folder_path) = LOWER(:dir) OR LOWER(folder_path) LIKE LOWER(:pfx)"));
        sel.bindValue(":dir", clean);
        sel.bindValue(":pfx", prefix);
    } else {
        sel.prepare(QStringLiteral("SELECT file_path FROM photos WHERE LOWER(folder_path) = LOWER(:dir)"));
        sel.bindValue(":dir", clean);
    }
    if (sel.exec()) {
        while (sel.next()) {
            removedPaths.append(sel.value(0).toString());
        }
    }

    db_.transaction();
    QSqlQuery delP(db_);
    if (includeSubfolders) {
        delP.prepare(QStringLiteral(
            "DELETE FROM photos WHERE LOWER(folder_path) = LOWER(:dir) OR LOWER(folder_path) LIKE LOWER(:pfx)"));
        delP.bindValue(":dir", clean);
        delP.bindValue(":pfx", prefix);
    } else {
        delP.prepare(QStringLiteral("DELETE FROM photos WHERE LOWER(folder_path) = LOWER(:dir)"));
        delP.bindValue(":dir", clean);
    }
    delP.exec();

    QSqlQuery delW(db_);
    if (includeSubfolders) {
        delW.prepare(QStringLiteral(
            "DELETE FROM watched_folders WHERE LOWER(folder_path) = LOWER(:dir) OR LOWER(folder_path) LIKE LOWER(:pfx)"));
        delW.bindValue(":dir", clean);
        delW.bindValue(":pfx", prefix);
    } else {
        delW.prepare(QStringLiteral("DELETE FROM watched_folders WHERE LOWER(folder_path) = LOWER(:dir)"));
        delW.bindValue(":dir", clean);
    }
    delW.exec();
    db_.commit();
    return removedPaths;
}

QList<QPair<qint64, QString>> LibraryDatabase::listAllPhotoIdsAndPaths() {
    QList<QPair<qint64, QString>> out;
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral("SELECT id, file_path FROM photos"))) {
        while (q.next()) {
            out.append({q.value(0).toLongLong(), q.value(1).toString()});
        }
    }
    return out;
}

QStringList LibraryDatabase::removePhotosByIds(const QList<qint64>& ids) {
    QStringList removedPaths;
    if (ids.isEmpty()) return removedPaths;

    db_.transaction();
    QSqlQuery sel(db_);
    sel.prepare(QStringLiteral("SELECT file_path FROM photos WHERE id = :id"));
    QSqlQuery del(db_);
    del.prepare(QStringLiteral("DELETE FROM photos WHERE id = :id"));
    for (qint64 id : ids) {
        sel.bindValue(":id", id);
        if (sel.exec() && sel.next()) {
            removedPaths.append(sel.value(0).toString());
        }
        del.bindValue(":id", id);
        del.exec();
    }
    db_.commit();
    return removedPaths;
}

PhotoRecord LibraryDatabase::rowToPhoto(const QSqlQuery& q) const {
    PhotoRecord r;
    r.id = q.value("id").toLongLong();
    r.filePath = q.value("file_path").toString();
    r.fileName = q.value("file_name").toString();
    r.folderPath = q.value("folder_path").toString();
    r.caption = q.value("caption").toString();
    r.starred = q.value("starred").toInt() != 0;
    r.width = q.value("width").toInt();
    r.height = q.value("height").toInt();
    r.fileSizeBytes = q.value("file_size").toLongLong();
    r.dateTaken = QDateTime::fromString(q.value("date_taken").toString(), Qt::ISODate);
    r.exif.camera = q.value("camera").toString();
    r.exif.aperture = q.value("aperture").toString();
    r.exif.shutterSpeed = q.value("shutter").toString();
    r.exif.focalLength = q.value("focal_length").toString();
    r.exif.iso = q.value("iso").toInt();

    const QByteArray jsonBytes = q.value("edits_json").toString().toUtf8();
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
    if (doc.isObject()) {
        r.edits = PhotoEdits::fromJson(doc.object());
    }
    return r;
}

QList<QPair<qint64, QString>> LibraryDatabase::listUnscannedPhotos(int limit) {
    QList<QPair<qint64, QString>> out;
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "SELECT id, file_path FROM photos WHERE COALESCE(faces_scanned, 0) = 0 ORDER BY date_taken DESC LIMIT :lim"));
    q.bindValue(":lim", std::max(1, limit));
    if (q.exec()) {
        while (q.next()) {
            out.append({q.value(0).toLongLong(), q.value(1).toString()});
        }
    }
    return out;
}

int LibraryDatabase::countUnscannedPhotos() {
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM photos WHERE COALESCE(faces_scanned, 0) = 0")) && q.next()) {
        return q.value(0).toInt();
    }
    return 0;
}

bool LibraryDatabase::resetAllFacesAndScanFlags() {
    db_.transaction();
    QSqlQuery q(db_);
    q.exec(QStringLiteral("DELETE FROM faces"));
    q.exec(QStringLiteral("DELETE FROM people"));
    q.exec(QStringLiteral("UPDATE photos SET faces_scanned = 0"));
    return db_.commit();
}

bool LibraryDatabase::markPhotoFacesScanned(qint64 photoId) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE photos SET faces_scanned = 1 WHERE id = :pid"));
    q.bindValue(":pid", photoId);
    return q.exec();
}

int LibraryDatabase::saveDetectedFacesForPhoto(qint64 photoId, const QList<DetectedFace>& detected) {
    db_.transaction();

    // Remove any previous face records for this photo before re-inserting
    QSqlQuery delOld(db_);
    delOld.prepare(QStringLiteral("DELETE FROM faces WHERE photo_id = :pid"));
    delOld.bindValue(":pid", photoId);
    delOld.exec();

    struct ClusterMem {
        qint64 id = 0;
        QByteArray centroid;
        QList<QByteArray> faceDescs;
        int faceCount = 0;
    };
    QList<ClusterMem> clusters;
    QHash<qint64, int> idToIdx;
    QSqlQuery qCl(db_);
    if (qCl.exec(QStringLiteral(
            "SELECT pe.id, pe.centroid, COUNT(f.id) AS cnt "
            "FROM people pe LEFT JOIN faces f ON f.person_id = pe.id "
            "WHERE pe.hidden = 0 GROUP BY pe.id"))) {
        while (qCl.next()) {
            ClusterMem cm;
            cm.id = qCl.value(0).toLongLong();
            cm.centroid = qCl.value(1).toByteArray();
            cm.faceCount = qCl.value(2).toInt();
            idToIdx.insert(cm.id, clusters.size());
            clusters.append(std::move(cm));
        }
    }
    {
        QSqlQuery qFd(db_);
        if (qFd.exec(QStringLiteral("SELECT person_id, descriptor FROM faces WHERE person_id IS NOT NULL AND descriptor IS NOT NULL"))) {
            while (qFd.next()) {
                const qint64 pid = qFd.value(0).toLongLong();
                const auto it = idToIdx.constFind(pid);
                if (it != idToIdx.constEnd()) {
                    const QByteArray d = qFd.value(1).toByteArray();
                    if (!d.isEmpty()) clusters[*it].faceDescs.append(d);
                }
            }
        }
    }

    int inserted = 0;
    const QString nowStr = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    for (const DetectedFace& df : detected) {
        if (df.descriptor.isEmpty() || df.thumbPng.isEmpty()) continue;

        int bestIdx = -1;
        double bestSim = 0.74; // Centroid-anchored threshold prevents cross-gender single-linkage chaining
        for (int i = 0; i < clusters.size(); ++i) {
            const double centSim = FaceRecognizer::cosineSimilarity(clusters[i].centroid, df.descriptor);
            if (centSim < 0.64) continue;
            double topFaceSim = centSim;
            for (const QByteArray& fd : clusters[i].faceDescs) {
                const double fSim = FaceRecognizer::cosineSimilarity(fd, df.descriptor);
                if (fSim > topFaceSim) topFaceSim = fSim;
            }
            const double score = 0.60 * centSim + 0.40 * topFaceSim;
            if (score > bestSim) {
                bestSim = score;
                bestIdx = i;
            }
        }

        qint64 assignedPersonId = 0;
        if (bestIdx >= 0) {
            ClusterMem& cm = clusters[bestIdx];
            assignedPersonId = cm.id;
            cm.centroid = FaceRecognizer::mergeCentroids(cm.centroid, cm.faceCount, df.descriptor);
            cm.faceDescs.append(df.descriptor);
            cm.faceCount += 1;

            QSqlQuery updP(db_);
            updP.prepare(QStringLiteral("UPDATE people SET centroid = :c WHERE id = :id"));
            updP.bindValue(":c", cm.centroid);
            updP.bindValue(":id", cm.id);
            updP.exec();
        } else {
            QSqlQuery insP(db_);
            insP.prepare(QStringLiteral("INSERT INTO people (name, centroid, cover_face_id, hidden, created_at) VALUES ('', :c, 0, 0, :dt)"));
            insP.bindValue(":c", df.descriptor);
            insP.bindValue(":dt", nowStr);
            if (insP.exec()) {
                assignedPersonId = insP.lastInsertId().toLongLong();
                ClusterMem cm;
                cm.id = assignedPersonId;
                cm.centroid = df.descriptor;
                cm.faceDescs.append(df.descriptor);
                cm.faceCount = 1;
                clusters.append(std::move(cm));
            }
        }

        if (assignedPersonId <= 0) continue;

        QSqlQuery insF(db_);
        insF.prepare(QStringLiteral(
            "INSERT INTO faces (photo_id, person_id, norm_x, norm_y, norm_w, norm_h, descriptor, thumb_png) "
            "VALUES (:pid, :per, :nx, :ny, :nw, :nh, :desc, :png)"));
        insF.bindValue(":pid", photoId);
        insF.bindValue(":per", assignedPersonId);
        insF.bindValue(":nx", df.normX);
        insF.bindValue(":ny", df.normY);
        insF.bindValue(":nw", df.normW);
        insF.bindValue(":nh", df.normH);
        insF.bindValue(":desc", df.descriptor);
        insF.bindValue(":png", df.thumbPng);
        if (insF.exec()) {
            const qint64 faceId = insF.lastInsertId().toLongLong();
            QSqlQuery updCover(db_);
            updCover.prepare(QStringLiteral("UPDATE people SET cover_face_id = :fid WHERE id = :id AND COALESCE(cover_face_id, 0) = 0"));
            updCover.bindValue(":fid", faceId);
            updCover.bindValue(":id", assignedPersonId);
            updCover.exec();
            ++inserted;
        }
    }

    // Prune any orphaned clusters that lost all faces
    QSqlQuery cleanP(db_);
    cleanP.exec(QStringLiteral("DELETE FROM people WHERE id NOT IN (SELECT DISTINCT person_id FROM faces WHERE person_id IS NOT NULL)"));

    QSqlQuery mark(db_);
    mark.prepare(QStringLiteral("UPDATE photos SET faces_scanned = 1 WHERE id = :pid"));
    mark.bindValue(":pid", photoId);
    mark.exec();

    db_.commit();
    return inserted;
}

QList<PersonRecord> LibraryDatabase::listPeople(bool includeHidden) {
    QList<PersonRecord> out;
    QString sql = QStringLiteral(
        "SELECT pe.id, COALESCE(pe.name, ''), pe.cover_face_id, pe.hidden, "
        "COUNT(f.id) AS fcnt, COUNT(DISTINCT f.photo_id) AS pcnt, "
        "COALESCE((SELECT f2.thumb_png FROM faces f2 WHERE f2.id = pe.cover_face_id), "
        "         (SELECT f3.thumb_png FROM faces f3 WHERE f3.person_id = pe.id LIMIT 1)) AS cover_png "
        "FROM people pe "
        "INNER JOIN faces f ON f.person_id = pe.id ");
    if (!includeHidden) {
        sql += QStringLiteral("WHERE pe.hidden = 0 ");
    }
    sql += QStringLiteral(
        "GROUP BY pe.id "
        "ORDER BY CASE WHEN COALESCE(pe.name, '') = '' THEN 1 ELSE 0 END ASC, "
        "LOWER(pe.name) ASC, pcnt DESC, pe.id ASC");

    QSqlQuery q(db_);
    if (q.exec(sql)) {
        while (q.next()) {
            PersonRecord pr;
            pr.id = q.value(0).toLongLong();
            pr.name = q.value(1).toString();
            pr.coverFaceId = q.value(2).toLongLong();
            pr.hidden = q.value(3).toInt() != 0;
            pr.faceCount = q.value(4).toInt();
            pr.photoCount = q.value(5).toInt();
            pr.coverThumbPng = q.value(6).toByteArray();
            out.append(std::move(pr));
        }
    }
    return out;
}

QList<FaceRecord> LibraryDatabase::listFacesForPerson(qint64 personId) {
    QList<FaceRecord> out;
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "SELECT f.id, f.photo_id, COALESCE(f.person_id, 0), COALESCE(pe.name, ''), "
        "p.file_path, p.file_name, f.norm_x, f.norm_y, f.norm_w, f.norm_h, f.thumb_png "
        "FROM faces f "
        "INNER JOIN photos p ON p.id = f.photo_id "
        "LEFT JOIN people pe ON pe.id = f.person_id "
        "WHERE f.person_id = :pid ORDER BY p.date_taken DESC"));
    q.bindValue(":pid", personId);
    if (q.exec()) {
        while (q.next()) {
            FaceRecord fr;
            fr.id = q.value(0).toLongLong();
            fr.photoId = q.value(1).toLongLong();
            fr.personId = q.value(2).toLongLong();
            fr.personName = q.value(3).toString();
            fr.filePath = q.value(4).toString();
            fr.fileName = q.value(5).toString();
            fr.normX = q.value(6).toDouble();
            fr.normY = q.value(7).toDouble();
            fr.normW = q.value(8).toDouble();
            fr.normH = q.value(9).toDouble();
            fr.thumbPng = q.value(10).toByteArray();
            out.append(std::move(fr));
        }
    }
    return out;
}

QList<FaceRecord> LibraryDatabase::listAllFaces(const QString& searchText) {
    QList<FaceRecord> out;
    QString sql = QStringLiteral(
        "SELECT f.id, f.photo_id, COALESCE(f.person_id, 0), COALESCE(pe.name, ''), "
        "p.file_path, p.file_name, f.norm_x, f.norm_y, f.norm_w, f.norm_h, f.thumb_png "
        "FROM faces f "
        "INNER JOIN photos p ON p.id = f.photo_id "
        "LEFT JOIN people pe ON pe.id = f.person_id "
        "WHERE COALESCE(pe.hidden, 0) = 0 ");
    if (!searchText.trimmed().isEmpty()) {
        sql += QStringLiteral("AND (pe.name LIKE :q OR p.file_name LIKE :q) ");
    }
    sql += QStringLiteral("ORDER BY CASE WHEN COALESCE(pe.name, '') = '' THEN 1 ELSE 0 END ASC, LOWER(pe.name) ASC, p.date_taken DESC");

    QSqlQuery q(db_);
    q.prepare(sql);
    if (!searchText.trimmed().isEmpty()) {
        q.bindValue(":q", QString("%%1%").arg(searchText.trimmed()));
    }
    if (q.exec()) {
        while (q.next()) {
            FaceRecord fr;
            fr.id = q.value(0).toLongLong();
            fr.photoId = q.value(1).toLongLong();
            fr.personId = q.value(2).toLongLong();
            fr.personName = q.value(3).toString();
            fr.filePath = q.value(4).toString();
            fr.fileName = q.value(5).toString();
            fr.normX = q.value(6).toDouble();
            fr.normY = q.value(7).toDouble();
            fr.normW = q.value(8).toDouble();
            fr.normH = q.value(9).toDouble();
            fr.thumbPng = q.value(10).toByteArray();
            out.append(std::move(fr));
        }
    }
    return out;
}

bool LibraryDatabase::renamePerson(qint64 personId, const QString& newName) {
    if (personId <= 0) return false;
    const QString trimmed = newName.trimmed();

    db_.transaction();
    qint64 mergeTargetId = 0;
    if (!trimmed.isEmpty()) {
        QSqlQuery findExisting(db_);
        findExisting.prepare(QStringLiteral(
            "SELECT id FROM people WHERE id <> :id AND LOWER(name) = LOWER(:nm) LIMIT 1"));
        findExisting.bindValue(":id", personId);
        findExisting.bindValue(":nm", trimmed);
        if (findExisting.exec() && findExisting.next()) {
            mergeTargetId = findExisting.value(0).toLongLong();
        }
    }

    if (mergeTargetId > 0) {
        QSqlQuery moveFaces(db_);
        moveFaces.prepare(QStringLiteral("UPDATE faces SET person_id = :target WHERE person_id = :src"));
        moveFaces.bindValue(":target", mergeTargetId);
        moveFaces.bindValue(":src", personId);
        moveFaces.exec();

        QSqlQuery delSrc(db_);
        delSrc.prepare(QStringLiteral("DELETE FROM people WHERE id = :src"));
        delSrc.bindValue(":src", personId);
        delSrc.exec();
    } else {
        QSqlQuery upd(db_);
        upd.prepare(QStringLiteral("UPDATE people SET name = :nm WHERE id = :id"));
        upd.bindValue(":nm", trimmed);
        upd.bindValue(":id", personId);
        upd.exec();
    }

    return db_.commit();
}

bool LibraryDatabase::mergePeople(qint64 targetPersonId, qint64 sourcePersonId) {
    if (targetPersonId <= 0 || sourcePersonId <= 0 || targetPersonId == sourcePersonId) {
        return false;
    }

    db_.transaction();

    QString targetName;
    QString sourceName;
    {
        QSqlQuery qn(db_);
        qn.prepare(QStringLiteral("SELECT id, COALESCE(name, '') FROM people WHERE id IN (:t, :s)"));
        qn.bindValue(":t", targetPersonId);
        qn.bindValue(":s", sourcePersonId);
        if (qn.exec()) {
            while (qn.next()) {
                const qint64 id = qn.value(0).toLongLong();
                const QString nm = qn.value(1).toString().trimmed();
                if (id == targetPersonId) targetName = nm;
                else if (id == sourcePersonId) sourceName = nm;
            }
        }
    }

    QSqlQuery moveFaces(db_);
    moveFaces.prepare(QStringLiteral("UPDATE faces SET person_id = :target WHERE person_id = :src"));
    moveFaces.bindValue(":target", targetPersonId);
    moveFaces.bindValue(":src", sourcePersonId);
    moveFaces.exec();

    // Recompute target centroid from all combined faces
    QByteArray newCentroid;
    int count = 0;
    {
        QSqlQuery qDesc(db_);
        qDesc.prepare(QStringLiteral("SELECT descriptor FROM faces WHERE person_id = :t"));
        qDesc.bindValue(":t", targetPersonId);
        if (qDesc.exec()) {
            while (qDesc.next()) {
                const QByteArray d = qDesc.value(0).toByteArray();
                if (d.isEmpty()) continue;
                newCentroid = FaceRecognizer::mergeCentroids(newCentroid, count, d);
                ++count;
            }
        }
    }

    QSqlQuery updTarget(db_);
    if (targetName.isEmpty() && !sourceName.isEmpty()) {
        updTarget.prepare(QStringLiteral("UPDATE people SET name = :nm, centroid = :c WHERE id = :t"));
        updTarget.bindValue(":nm", sourceName);
    } else {
        updTarget.prepare(QStringLiteral("UPDATE people SET centroid = :c WHERE id = :t"));
    }
    updTarget.bindValue(":c", newCentroid);
    updTarget.bindValue(":t", targetPersonId);
    updTarget.exec();

    QSqlQuery delPairs(db_);
    delPairs.prepare(QStringLiteral("DELETE FROM rejected_person_pairs WHERE person_a = :src OR person_b = :src"));
    delPairs.bindValue(":src", sourcePersonId);
    delPairs.exec();

    QSqlQuery delSrc(db_);
    delSrc.prepare(QStringLiteral("DELETE FROM people WHERE id = :src"));
    delSrc.bindValue(":src", sourcePersonId);
    delSrc.exec();

    return db_.commit();
}

int LibraryDatabase::autoClusterPeople(double threshold) {
    int mergedCount = 0;

    QSet<QPair<qint64, qint64>> rejected;
    {
        QSqlQuery qr(db_);
        if (qr.exec(QStringLiteral("SELECT person_a, person_b FROM rejected_person_pairs"))) {
            while (qr.next()) {
                rejected.insert({qr.value(0).toLongLong(), qr.value(1).toLongLong()});
            }
        }
    }

    for (int iter = 0; iter < 120; ++iter) {
        const QList<PersonRecord> people = listPeople(false);
        if (people.size() < 2) break;

        QHash<qint64, QByteArray> centroids;
        QHash<qint64, QList<QByteArray>> faceDescs;
        {
            QSqlQuery qc(db_);
            if (qc.exec(QStringLiteral("SELECT id, centroid FROM people WHERE hidden = 0"))) {
                while (qc.next()) {
                    centroids.insert(qc.value(0).toLongLong(), qc.value(1).toByteArray());
                }
            }
            QSqlQuery qf(db_);
            if (qf.exec(QStringLiteral("SELECT person_id, descriptor FROM faces WHERE person_id IS NOT NULL"))) {
                while (qf.next()) {
                    const qint64 pid = qf.value(0).toLongLong();
                    const QByteArray d = qf.value(1).toByteArray();
                    if (!d.isEmpty()) faceDescs[pid].append(d);
                }
            }
        }

        qint64 bestTarget = 0;
        qint64 bestSource = 0;
        double bestScore = threshold;

        for (int i = 0; i < people.size(); ++i) {
            for (int j = i + 1; j < people.size(); ++j) {
                const PersonRecord& pA = people[i];
                const PersonRecord& pB = people[j];
                // Never merge two separately named people
                if (!pA.name.trimmed().isEmpty() && !pB.name.trimmed().isEmpty()) {
                    continue;
                }
                const qint64 keyA = std::min(pA.id, pB.id);
                const qint64 keyB = std::max(pA.id, pB.id);
                if (rejected.contains({keyA, keyB})) continue;

                const double centSim = FaceRecognizer::cosineSimilarity(centroids.value(pA.id), centroids.value(pB.id));
                if (centSim < 0.64) continue;
                double bestPairSim = centSim;
                const QList<QByteArray>& dA = faceDescs[pA.id];
                const QList<QByteArray>& dB = faceDescs[pB.id];
                for (const QByteArray& a : dA) {
                    for (const QByteArray& b : dB) {
                        const double fs = FaceRecognizer::cosineSimilarity(a, b);
                        if (fs > bestPairSim) bestPairSim = fs;
                    }
                }
                const double sim = 0.60 * centSim + 0.40 * bestPairSim;
                if (sim >= bestScore) {
                    bestScore = sim;
                    const bool bWins = (pA.name.isEmpty() && !pB.name.isEmpty()) ||
                                       (pA.name.isEmpty() == pB.name.isEmpty() &&
                                        (pB.faceCount > pA.faceCount || (pB.faceCount == pA.faceCount && pB.id < pA.id)));
                    bestTarget = bWins ? pB.id : pA.id;
                    bestSource = bWins ? pA.id : pB.id;
                }
            }
        }

        if (bestTarget <= 0 || bestSource <= 0) break;
        if (!mergePeople(bestTarget, bestSource)) break;
        ++mergedCount;
    }

    return mergedCount;
}

bool LibraryDatabase::rejectPersonMergePair(qint64 personIdA, qint64 personIdB) {
    if (personIdA <= 0 || personIdB <= 0 || personIdA == personIdB) return false;
    const qint64 a = std::min(personIdA, personIdB);
    const qint64 b = std::max(personIdA, personIdB);
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO rejected_person_pairs (person_a, person_b) VALUES (:a, :b)"));
    q.bindValue(":a", a);
    q.bindValue(":b", b);
    return q.exec();
}

QList<PersonMergeSuggestion> LibraryDatabase::listMergeSuggestions(double minSimilarity, int maxCount) {
    QList<PersonMergeSuggestion> out;
    const QList<PersonRecord> people = listPeople(false);
    if (people.size() < 2) return out;

    QSet<QPair<qint64, qint64>> rejected;
    {
        QSqlQuery qr(db_);
        if (qr.exec(QStringLiteral("SELECT person_a, person_b FROM rejected_person_pairs"))) {
            while (qr.next()) {
                rejected.insert({qr.value(0).toLongLong(), qr.value(1).toLongLong()});
            }
        }
    }

    QHash<qint64, QByteArray> centroids;
    QHash<qint64, QList<QByteArray>> faceDescs;
    {
        QSqlQuery qc(db_);
        if (qc.exec(QStringLiteral("SELECT id, centroid FROM people WHERE hidden = 0"))) {
            while (qc.next()) {
                centroids.insert(qc.value(0).toLongLong(), qc.value(1).toByteArray());
            }
        }
        QSqlQuery qf(db_);
        if (qf.exec(QStringLiteral("SELECT person_id, descriptor FROM faces WHERE person_id IS NOT NULL"))) {
            while (qf.next()) {
                const qint64 pid = qf.value(0).toLongLong();
                const QByteArray d = qf.value(1).toByteArray();
                if (!d.isEmpty()) faceDescs[pid].append(d);
            }
        }
    }

    for (int i = 0; i < people.size(); ++i) {
        for (int j = i + 1; j < people.size(); ++j) {
            const PersonRecord& pA = people[i];
            const PersonRecord& pB = people[j];
            const qint64 keyA = std::min(pA.id, pB.id);
            const qint64 keyB = std::max(pA.id, pB.id);
            if (rejected.contains({keyA, keyB})) continue;

            const double centSim = FaceRecognizer::cosineSimilarity(centroids.value(pA.id), centroids.value(pB.id));
            if (centSim < 0.50) continue;
            double topPairSim = centSim;
            const QList<QByteArray> dA = faceDescs.value(pA.id);
            const QList<QByteArray> dB = faceDescs.value(pB.id);
            for (const QByteArray& a : dA) {
                for (const QByteArray& b : dB) {
                    const double s = FaceRecognizer::cosineSimilarity(a, b);
                    if (s > topPairSim) topPairSim = s;
                }
            }
            const double bestSim = 0.60 * centSim + 0.40 * topPairSim;
            if (bestSim >= minSimilarity) {
                PersonMergeSuggestion sug;
                // Prefer named or larger pack as primary
                const bool bBetter = (pA.name.isEmpty() && !pB.name.isEmpty()) ||
                                     (pA.name.isEmpty() == pB.name.isEmpty() && pB.faceCount > pA.faceCount);
                sug.primary = bBetter ? pB : pA;
                sug.secondary = bBetter ? pA : pB;
                sug.similarity = bestSim;
                out.append(std::move(sug));
            }
        }
    }

    std::sort(out.begin(), out.end(), [](const PersonMergeSuggestion& x, const PersonMergeSuggestion& y) {
        return x.similarity > y.similarity;
    });
    if (out.size() > maxCount) {
        out.resize(maxCount);
    }
    return out;
}

QList<QPair<PersonRecord, double>> LibraryDatabase::listMergeCandidatesFor(qint64 personId) {
    QList<QPair<PersonRecord, double>> out;
    const QList<PersonRecord> people = listPeople(false);
    if (people.size() < 2) return out;

    QHash<qint64, QByteArray> centroids;
    QHash<qint64, QList<QByteArray>> faceDescs;
    {
        QSqlQuery qc(db_);
        if (qc.exec(QStringLiteral("SELECT id, centroid FROM people WHERE hidden = 0"))) {
            while (qc.next()) {
                centroids.insert(qc.value(0).toLongLong(), qc.value(1).toByteArray());
            }
        }
        QSqlQuery qf(db_);
        if (qf.exec(QStringLiteral("SELECT person_id, descriptor FROM faces WHERE person_id IS NOT NULL"))) {
            while (qf.next()) {
                const qint64 pid = qf.value(0).toLongLong();
                const QByteArray d = qf.value(1).toByteArray();
                if (!d.isEmpty()) faceDescs[pid].append(d);
            }
        }
    }

    const QList<QByteArray> myDescs = faceDescs.value(personId);
    const QByteArray myCent = centroids.value(personId);

    for (const PersonRecord& other : people) {
        if (other.id == personId) continue;
        double bestSim = FaceRecognizer::cosineSimilarity(myCent, centroids.value(other.id));
        const QList<QByteArray> oDescs = faceDescs.value(other.id);
        for (const QByteArray& a : myDescs) {
            for (const QByteArray& b : oDescs) {
                const double s = FaceRecognizer::cosineSimilarity(a, b);
                if (s > bestSim) bestSim = s;
            }
        }
        out.append({other, bestSim});
    }

    std::sort(out.begin(), out.end(), [](const QPair<PersonRecord, double>& x, const QPair<PersonRecord, double>& y) {
        return x.second > y.second;
    });
    return out;
}

static void refreshOrPrunePersonCentroid(QSqlDatabase& db, qint64 personId) {
    if (personId <= 0) return;
    QByteArray newCentroid;
    int count = 0;
    {
        QSqlQuery qd(db);
        qd.prepare(QStringLiteral("SELECT descriptor FROM faces WHERE person_id = :pid"));
        qd.bindValue(":pid", personId);
        if (qd.exec()) {
            while (qd.next()) {
                const QByteArray d = qd.value(0).toByteArray();
                if (!d.isEmpty()) {
                    newCentroid = FaceRecognizer::mergeCentroids(newCentroid, count, d);
                    ++count;
                }
            }
        }
    }
    if (count == 0) {
        QSqlQuery qCount(db);
        qCount.prepare(QStringLiteral("SELECT COUNT(*) FROM faces WHERE person_id = :pid"));
        qCount.bindValue(":pid", personId);
        if (qCount.exec() && qCount.next() && qCount.value(0).toInt() == 0) {
            QSqlQuery delP(db);
            delP.prepare(QStringLiteral("DELETE FROM people WHERE id = :pid"));
            delP.bindValue(":pid", personId);
            delP.exec();
            QSqlQuery delPairs(db);
            delPairs.prepare(QStringLiteral("DELETE FROM rejected_person_pairs WHERE person_a = :pid OR person_b = :pid"));
            delPairs.bindValue(":pid", personId);
            delPairs.exec();
            return;
        }
    }
    QSqlQuery upd(db);
    upd.prepare(QStringLiteral("UPDATE people SET centroid = :c WHERE id = :pid"));
    upd.bindValue(":c", newCentroid);
    upd.bindValue(":pid", personId);
    upd.exec();
}

bool LibraryDatabase::removePhotosFromPerson(qint64 personId, const QList<qint64>& photoIds) {
    if (personId <= 0 || photoIds.isEmpty()) return false;
    db_.transaction();
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE faces SET person_id = NULL WHERE person_id = :pid AND photo_id = :phid"));
    for (qint64 phid : photoIds) {
        if (phid <= 0) continue;
        q.bindValue(":pid", personId);
        q.bindValue(":phid", phid);
        q.exec();
    }
    refreshOrPrunePersonCentroid(db_, personId);
    return db_.commit();
}

qint64 LibraryDatabase::movePhotosToPerson(qint64 fromPersonId,
                                           const QList<qint64>& photoIds,
                                           qint64 targetPersonId,
                                           const QString& newPersonName) {
    if (photoIds.isEmpty()) return 0;
    db_.transaction();

    qint64 destId = targetPersonId;
    const QString trimmedName = newPersonName.trimmed();
    if (destId <= 0) {
        if (!trimmedName.isEmpty()) {
            QSqlQuery findN(db_);
            findN.prepare(QStringLiteral("SELECT id FROM people WHERE LOWER(name) = LOWER(:nm) LIMIT 1"));
            findN.bindValue(":nm", trimmedName);
            if (findN.exec() && findN.next()) {
                destId = findN.value(0).toLongLong();
            }
        }
        if (destId <= 0) {
            QSqlQuery ins(db_);
            ins.prepare(QStringLiteral(
                "INSERT INTO people (name, centroid, cover_face_id, hidden, created_at) "
                "VALUES (:nm, zeroblob(0), 0, 0, :dt)"));
            ins.bindValue(":nm", trimmedName);
            ins.bindValue(":dt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
            if (ins.exec()) {
                destId = ins.lastInsertId().toLongLong();
            }
        }
    }

    if (destId <= 0) {
        db_.rollback();
        return 0;
    }

    QSqlQuery mv(db_);
    if (fromPersonId > 0) {
        mv.prepare(QStringLiteral("UPDATE faces SET person_id = :dest WHERE person_id = :src AND photo_id = :phid"));
        for (qint64 phid : photoIds) {
            if (phid <= 0) continue;
            mv.bindValue(":dest", destId);
            mv.bindValue(":src", fromPersonId);
            mv.bindValue(":phid", phid);
            mv.exec();
        }
        if (fromPersonId != destId) {
            refreshOrPrunePersonCentroid(db_, fromPersonId);
        }
    } else {
        mv.prepare(QStringLiteral("UPDATE faces SET person_id = :dest WHERE photo_id = :phid"));
        QSqlQuery insFace(db_);
        insFace.prepare(QStringLiteral(
            "INSERT INTO faces (photo_id, person_id, norm_x, norm_y, norm_w, norm_h, descriptor, thumb_png) "
            "VALUES (:phid, :dest, 0.0, 0.0, 1.0, 1.0, zeroblob(0), zeroblob(0))"));
        for (qint64 phid : photoIds) {
            if (phid <= 0) continue;
            mv.bindValue(":dest", destId);
            mv.bindValue(":phid", phid);
            mv.exec();
            if (mv.numRowsAffected() == 0) {
                insFace.bindValue(":phid", phid);
                insFace.bindValue(":dest", destId);
                insFace.exec();
            }
        }
    }

    refreshOrPrunePersonCentroid(db_, destId);
    if (!db_.commit()) return 0;
    return destId;
}

bool LibraryDatabase::setPersonHidden(qint64 personId, bool hidden) {
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("UPDATE people SET hidden = :h WHERE id = :id"));
    q.bindValue(":h", hidden ? 1 : 0);
    q.bindValue(":id", personId);
    return q.exec();
}

bool LibraryDatabase::deleteFace(qint64 faceId) {
    db_.transaction();
    qint64 affectedPerson = 0;
    {
        QSqlQuery qp(db_);
        qp.prepare(QStringLiteral("SELECT person_id FROM faces WHERE id = :fid"));
        qp.bindValue(":fid", faceId);
        if (qp.exec() && qp.next()) {
            affectedPerson = qp.value(0).toLongLong();
        }
    }

    QSqlQuery del(db_);
    del.prepare(QStringLiteral("DELETE FROM faces WHERE id = :fid"));
    del.bindValue(":fid", faceId);
    del.exec();

    if (affectedPerson > 0) {
        refreshOrPrunePersonCentroid(db_, affectedPerson);
    } else {
        QSqlQuery cleanP(db_);
        cleanP.exec(QStringLiteral("DELETE FROM people WHERE id NOT IN (SELECT DISTINCT person_id FROM faces WHERE person_id IS NOT NULL)"));
    }
    return db_.commit();
}

} // namespace lumina
