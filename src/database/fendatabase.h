#ifndef FENDATABASE_H_INCLUDED
#define FENDATABASE_H_INCLUDED

#include "database.h"

#include <QFile>
#include <QVector>

/**
 * @ingroup Database
 *
 * The FENDatabase class represents a collection of
 * chess positions stored in a text file.
 *
 * Each non-empty line contains one FEN position.
 *
 * Every position is treated as a separate game
 * without moves.
 *
 * The database is read-only.
 */
class FENDatabase : public Database
{
public:
    FENDatabase();
    ~FENDatabase() override;

    // Database operations
    bool open(const QString& filename, bool utf8) override;
    bool parseFile() override;

    QString filename() const override;

    bool hasIndexFile() const override
    {
        return false;
    }

    bool isReadOnly() const override
    {
        return true;
    }

    // Game operations
    bool loadGame(GameId gameId, GameX& game) override;

    void loadGameMoves(GameId gameId,
                       GameX& game) override;

    int findPosition(GameId gameId,
                     const BoardX& position) override;

    // Database information
    quint64 count() const override;

    // FEN-specific functionality
    QString fen(GameId gameId) const;

private:
    struct FenEntry
    {
        qint64 offset;
        quint64 lineNumber;
    };

    void parseTagsIntoIndex(int index, const QString& fen);
    bool validGameId(GameId gameId) const;
    static bool validFen(const QString& fen);
    static QString normalizeFen(const QString& fen);

private:
    QString m_filename;

    QVector<FenEntry> m_entries;
};

#endif