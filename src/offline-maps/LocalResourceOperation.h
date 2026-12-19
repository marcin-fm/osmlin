#pragma once

#include "MapCatalog.h"

#include <QString>

class LocalResourceOperation
{
public:
    enum Operation { Backup, Restore, Delete };
    enum Recovery { None, MetadataOnly, Recovered };
    struct Request {
        QString name;
        bool backedUp;
        Operation operation;
        MapCatalog::Type type;
        QString directory;
        QString activePath;
    };
    struct Result {
        QString error;
        Recovery recovery = None;
    };

    static QString journalPreflight(const Request &request);
    static Result execute(const Request &request);
};
