// Checked oracle for the closed selector fixture, independent of the consent walker.
QMap<QString, QByteArray> snapshot(const QString &root)
{
    QMap<QString, QByteArray> files;
    // Independent oracle: scandir reports errors, including partial enumeration.
    dirent **items = nullptr;
    const int n = ::scandir(QFile::encodeName(root).constData(), &items, nullptr, nullptr);
    if (n < 0) qFatal("Incomplete fixture enumeration");
    for (int i = 0; i < n; ++i) {
        const QByteArray raw(items[i]->d_name);
        ::free(items[i]);
        if (raw == "." || raw == "..") continue;
        const auto path = root + "/" + QString::fromUtf8(raw);
        const auto native = QFile::encodeName(path);
        struct stat st {};
        if (!raw.isValidUtf8() || files.contains(path) || ::lstat(native.constData(), &st))
            qFatal("Invalid fixture entry");
        if (S_ISDIR(st.st_mode)) {
            files.insert(path, "dir");
            files.insert(snapshot(path));
        } else if (S_ISLNK(st.st_mode)) {
            char link[4096];
            const auto length = ::readlink(native.constData(), link, sizeof(link));
            if (length < 0 || length >= qsizetype(sizeof(link))) qFatal("Invalid fixture link");
            files.insert(path, "link:" + QByteArray(link, length));
        } else if (S_ISREG(st.st_mode)) {
            QFile file(path);
            if (!file.open(QFile::ReadOnly)) qFatal("Missing snapshot file");
            const auto bytes = file.readAll();
            if (file.error() != QFile::NoError || bytes.size() != st.st_size) qFatal("Short snapshot");
            files.insert(path, "file:" + bytes);
        } else qFatal("Unexpected fixture type");
    }
    ::free(items);
    return files;
}
