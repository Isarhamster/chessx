#include "board.h"
#include "gamecursor.h"
#include "fendatabase.h"
#include "tags.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

FENDatabase::FENDatabase()
    : Database()
{
}

FENDatabase::~FENDatabase()
{
}

bool FENDatabase::open(const QString& filename, bool utf8)
{
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    m_filename = filename;
    setUtf8(utf8);
    m_index.clear();
    m_entries.clear();
    m_break = false;
    return true;
}

QString FENDatabase::filename() const
{
    return m_filename;
}

quint64 FENDatabase::count() const
{
    return m_index.count();
    return static_cast<quint64>(m_entries.size());
}

bool FENDatabase::validGameId(GameId gameId) const
{
    return static_cast<quint64>(gameId) < count();
}

QString FENDatabase::normalizeFen(const QString& fen)
{
    return fen.simplified();
}

bool FENDatabase::validFen(const QString& fen)
{
    BoardX b;
    return b.fromFen(fen);
}

void FENDatabase::parseTagsIntoIndex(int index, const QString& fen)
{
    m_index.setTag_nolock(TagNameSetUp, "1", index);
    m_index.setTag_nolock(TagNameFEN, fen, index);
    m_index.setTag_nolock(TagNameResult, "*", index);
}

bool FENDatabase::parseFile()
{
    QFile file(m_filename);

    if (!file.open(QIODevice::ReadOnly))
        return false;

    m_index.clear();
    m_break = false;

    const qint64 fileSize = file.size();

    quint64 lineNumber = 0;
    int previousProgress = -1;

    while (!file.atEnd())
    {
        if (m_break)
        {
            m_index.clear();
            return false;
        }

        const qint64 offset = file.pos();
        QByteArray line = file.readLine();
        ++lineNumber;

        // Remove UTF-8 BOM from first line
        if (lineNumber == 1 &&
            line.startsWith("\xEF\xBB\xBF"))
        {
            line.remove(0, 3);
            setHadBOM(true);
        }

        const QString text =
            QString::fromUtf8(line).trimmed();

        // Ignore empty lines
        if (text.isEmpty())
            continue;

        if (text.startsWith("#"))
            continue;

        const QString normalized = normalizeFen(text);

        if (!validFen(normalized))
            continue;

        FenEntry entry;

        entry.offset = offset;
        entry.lineNumber = lineNumber;

        int index = m_index.add();
        parseTagsIntoIndex(index, normalized); // This will parse the tags into memory

        m_entries.append(entry);

        // Report progress
        if (fileSize > 0)
        {
            const int percentage =
                static_cast<int>(
                    (100 * file.pos()) / fileSize
                    );

            if (percentage != previousProgress)
            {
                previousProgress = percentage;
                emit progress(percentage);
            }
        }
    }

    if (file.error() != QFileDevice::NoError)
    {
        m_entries.clear();
        return false;
    }

    emit progress(100);
    return true;
}

QString FENDatabase::fen(GameId gameId) const
{
    if (!validGameId(gameId))
        return QString();

    return m_index.tagValue(TagNameFEN, gameId);
}

bool FENDatabase::loadGame(GameId gameId, GameX& game)
{
    if (!validGameId(gameId))
        return false;

    const QString position = fen(gameId);

    if (position.isEmpty())
        return false;

    // Reset game
    game = GameX();

    // Set starting position.
    // This call must use the actual GameX API.
    game.dbSetStartingBoard(position, isUtf8());
    game.setTag(TagNameSetUp, "1");
    game.setTag(TagNameFEN, position);
    game.setTag(TagNameResult, "*");

    return true;
}

void FENDatabase::loadGameMoves(
    GameId gameId,
    GameX& game)
{
    loadGame(gameId, game);
}

int FENDatabase::findPosition(
    GameId gameId,
    const BoardX& position)
{
    if (!validGameId(gameId))
        return -1;

    QString storedFen = fen(gameId);
    BoardX b;
    if (b.fromFen(storedFen))
    {
        if (b == position) return ROOT_NODE;
    }

    return NO_MOVE;
}