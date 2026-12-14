#include "duckdbdatabase.h"
#include "duckdb.h"
#include "tags.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

namespace {
void logDuckDbError(const QString& context, const QString& detail)
{
    QString logPath = QDir(QCoreApplication::applicationDirPath()).filePath("duckdb_error.log");
    QFile f(logPath);
    if (f.open(QIODevice::Append | QIODevice::Text))
    {
        QTextStream out(&f);
        out << QDateTime::currentDateTime().toString(Qt::ISODate)
            << " [" << context << "] " << detail << "\n";
    }
}

QString sqlLiteral(const QString& value)
{
    QString escaped = value;
    escaped.replace('\'', "''");
    return QString("'%1'").arg(escaped);
}

QString getStringCell(duckdb_result* res, idx_t col, idx_t row)
{
    if (duckdb_value_is_null(res, col, row))
    {
        return QString();
    }
    char* val = duckdb_value_varchar(res, col, row);
    if (!val)
    {
        return QString();
    }
    QString str = QString::fromUtf8(val);
    duckdb_free(val);
    return str;
}
} // namespace

DuckDbDatabase::DuckDbDatabase()
    : Database()
    , m_db(nullptr)
    , m_conn(nullptr)
{
}

DuckDbDatabase::~DuckDbDatabase()
{
    close();
}

void DuckDbDatabase::close()
{
    if (m_conn)
    {
        duckdb_disconnect(&m_conn);
        m_conn = nullptr;
    }
    if (m_db)
    {
        duckdb_close(&m_db);
        m_db = nullptr;
    }
    m_gameDbIds.clear();
    m_dbIdToGameId.clear();
    m_index.clear();
}

bool DuckDbDatabase::open(const QString& filename, bool)
{
    close();
    m_filename = filename;

    duckdb_config config;
    if (duckdb_create_config(&config) == DuckDBError)
    {
        logDuckDbError("open", "duckdb_create_config failed");
        return false;
    }
    duckdb_set_config(config, "access_mode", "READ_ONLY");
    duckdb_set_config(config, "allow_unsigned_extensions", "true");

    char* errorMsg = nullptr;
    QString nativeDbPath = QDir::toNativeSeparators(filename);
    if (duckdb_open_ext(nativeDbPath.toUtf8().constData(), &m_db, config, &errorMsg) == DuckDBError)
    {
        QString err = errorMsg ? QString::fromUtf8(errorMsg) : QStringLiteral("unknown open error");
        logDuckDbError("open_ext", nativeDbPath + " -> " + err);
        if (errorMsg)
        {
            duckdb_free(errorMsg);
        }
        duckdb_destroy_config(&config);
        return false;
    }
    duckdb_destroy_config(&config);

    if (duckdb_connect(m_db, &m_conn) == DuckDBError)
    {
        logDuckDbError("connect", "duckdb_connect failed");
        close();
        return false;
    }

    // Load aixchess.duckdb_extension from the application directory
    QString appDir = QCoreApplication::applicationDirPath();
    QString extPath = QDir(appDir).filePath("aixchess.duckdb_extension");
    if (!QFileInfo::exists(extPath))
    {
        extPath = QDir::current().filePath("aixchess.duckdb_extension");
    }

    if (QFileInfo::exists(extPath))
    {
        QString nativeExt = QDir::toNativeSeparators(extPath);
        QString loadSql = QString("LOAD %1;").arg(sqlLiteral(nativeExt));
        duckdb_result res;
        if (duckdb_query(m_conn, loadSql.toUtf8().constData(), &res) == DuckDBError)
        {
            const char* err = duckdb_result_error(&res);
            logDuckDbError("load_extension", nativeExt + " -> " + (err ? QString::fromUtf8(err) : QStringLiteral("unknown")));
            duckdb_destroy_result(&res);

            // Fallback: FORCE INSTALL then LOAD aixchess
            QString installSql = QString("FORCE INSTALL %1; LOAD aixchess;").arg(sqlLiteral(nativeExt));
            duckdb_result res2;
            if (duckdb_query(m_conn, installSql.toUtf8().constData(), &res2) == DuckDBError)
            {
                const char* err2 = duckdb_result_error(&res2);
                logDuckDbError("install_extension", err2 ? QString::fromUtf8(err2) : QStringLiteral("unknown"));
            }
            duckdb_destroy_result(&res2);
        }
        else
        {
            duckdb_destroy_result(&res);
        }
    }
    else
    {
        logDuckDbError("extension_missing", "Could not find aixchess.duckdb_extension in " + appDir);
    }

    return true;
}

bool DuckDbDatabase::parseFile()
{
    if (!m_conn)
    {
        return false;
    }

    m_index.init();
    m_gameDbIds.clear();
    m_dbIdToGameId.clear();

    const char* sql =
        "SELECT id, event, site, round, fen, white, black, "
        "white_rating, black_rating, white_title, black_title, "
        "result, ply_count, strftime(utc_timestamp, '%Y.%m.%d') AS date_str "
        "FROM games ORDER BY id ASC;";

    duckdb_result res;
    if (duckdb_query(m_conn, sql, &res) == DuckDBError)
    {
        const char* err = duckdb_result_error(&res);
        logDuckDbError("parseFile", err ? QString::fromUtf8(err) : QStringLiteral("query failed"));
        duckdb_destroy_result(&res);
        return false;
    }

    idx_t rowCount = duckdb_row_count(&res);
    m_index.reserve(static_cast<quint32>(rowCount));
    m_gameDbIds.reserve(static_cast<int>(rowCount));

    for (idx_t r = 0; r < rowCount; ++r)
    {
        int dbId = duckdb_value_int32(&res, 0, r);
        GameId gid = m_index.add();
        m_gameDbIds.append(dbId);
        m_dbIdToGameId.insert(dbId, gid);

        QString event = getStringCell(&res, 1, r);
        QString site = getStringCell(&res, 2, r);
        QString round = getStringCell(&res, 3, r);
        QString fen = getStringCell(&res, 4, r);
        QString white = getStringCell(&res, 5, r);
        QString black = getStringCell(&res, 6, r);
        int whiteElo = duckdb_value_is_null(&res, 7, r) ? 0 : duckdb_value_int32(&res, 7, r);
        int blackElo = duckdb_value_is_null(&res, 8, r) ? 0 : duckdb_value_int32(&res, 8, r);
        QString whiteTitle = getStringCell(&res, 9, r);
        QString blackTitle = getStringCell(&res, 10, r);
        QString result = getStringCell(&res, 11, r);
        int plyCount = duckdb_value_is_null(&res, 12, r) ? 0 : duckdb_value_int32(&res, 12, r);
        QString dateStr = getStringCell(&res, 13, r);

        if (!event.isEmpty()) m_index.setTag_nolock(TagNameEvent, event, gid);
        if (!site.isEmpty()) m_index.setTag_nolock(TagNameSite, site, gid);
        if (!round.isEmpty()) m_index.setTag_nolock(TagNameRound, round, gid);
        if (!fen.isEmpty()) m_index.setTag_nolock(TagNameFEN, fen, gid);
        m_index.setTag_nolock(TagNameWhite, white.isEmpty() ? "?" : white, gid);
        m_index.setTag_nolock(TagNameBlack, black.isEmpty() ? "?" : black, gid);
        if (whiteElo > 0) m_index.setTag_nolock(TagNameWhiteElo, QString::number(whiteElo), gid);
        if (blackElo > 0) m_index.setTag_nolock(TagNameBlackElo, QString::number(blackElo), gid);
        if (!whiteTitle.isEmpty()) m_index.setTag_nolock("WhiteTitle", whiteTitle, gid);
        if (!blackTitle.isEmpty()) m_index.setTag_nolock("BlackTitle", blackTitle, gid);
        m_index.setTag_nolock(TagNameResult, result.isEmpty() ? "*" : result, gid);
        if (plyCount > 0) m_index.setTag_nolock(TagNamePlyCount, QString::number(plyCount), gid);
        if (!dateStr.isEmpty()) m_index.setTag_nolock(TagNameDate, dateStr, gid);
        m_index.setValidFlag(gid, true);
    }

    duckdb_destroy_result(&res);
    return true;
}

bool DuckDbDatabase::loadGame(GameId gameId, GameX& game)
{
    if (!m_conn || gameId >= static_cast<GameId>(m_gameDbIds.size()))
    {
        return false;
    }
    game.clear();
    m_index.loadGameHeaders(gameId, game);
    loadGameMoves(gameId, game);
    return true;
}

void DuckDbDatabase::loadGameMoves(GameId gameId, GameX& game)
{
    if (!m_conn || gameId >= static_cast<GameId>(m_gameDbIds.size()))
    {
        return;
    }
    QString fen = m_index.tagValue(TagNameFEN, gameId);
    if (!fen.isEmpty())
    {
        BoardX b;
        if (b.fromFen(fen))
        {
            game.setStartingBoard(b, QString(), b.chess960());
        }
    }
}

int DuckDbDatabase::findPosition(GameId index, const BoardX& position)
{
    if (!m_conn || index >= static_cast<GameId>(m_gameDbIds.size()))
    {
        return NO_MOVE;
    }

    int dbId = m_gameDbIds.at(static_cast<int>(index));
    QString fen = position.toFen();
    QString sql = QString(
        "SELECT matches_fen(movedata, %1, COALESCE(fen, 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1')) "
        "FROM games WHERE id = %2;")
        .arg(sqlLiteral(fen))
        .arg(dbId);

    duckdb_result res;
    if (duckdb_query(m_conn, sql.toUtf8().constData(), &res) == DuckDBError)
    {
        duckdb_destroy_result(&res);
        return NO_MOVE;
    }

    bool matched = false;
    if (duckdb_row_count(&res) > 0 && !duckdb_value_is_null(&res, 0, 0))
    {
        matched = duckdb_value_boolean(&res, 0, 0);
    }
    duckdb_destroy_result(&res);
    return matched ? 1 : NO_MOVE;
}

unsigned int DuckDbDatabase::getMoveMapForBoard(const BoardX& board, QMap<Move, MoveData>& moves)
{
    if (!m_conn)
    {
        return 0;
    }

    QString fen = board.toFen();
    QString sql = QString(
        "WITH matching AS ("
        "  SELECT next_move_at_fen(movedata, %1, COALESCE(fen, 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1')) AS next_move, "
        "         result, "
        "         (COALESCE(white_rating, 0) + COALESCE(black_rating, 0)) / 2 AS avg_elo, "
        "         EXTRACT(YEAR FROM utc_timestamp) AS yr "
        "  FROM games"
        ") "
        "SELECT next_move, "
        "       COUNT(*) AS total, "
        "       SUM(CASE WHEN result = '1-0' THEN 1 ELSE 0 END) AS w, "
        "       SUM(CASE WHEN result = '1/2-1/2' THEN 1 ELSE 0 END) AS d, "
        "       SUM(CASE WHEN result = '0-1' THEN 1 ELSE 0 END) AS b, "
        "       CAST(AVG(NULLIF(avg_elo, 0)) AS INTEGER) AS elo, "
        "       CAST(MIN(yr) AS INTEGER) AS first_yr, "
        "       CAST(MAX(yr) AS INTEGER) AS last_yr, "
        "       CAST(AVG(yr) AS INTEGER) AS avg_yr "
        "FROM matching "
        "WHERE next_move IS NOT NULL AND next_move <> '' "
        "GROUP BY next_move;")
        .arg(sqlLiteral(fen));

    duckdb_result res;
    if (duckdb_query(m_conn, sql.toUtf8().constData(), &res) == DuckDBError)
    {
        duckdb_destroy_result(&res);
        return 0;
    }

    unsigned int totalGames = 0;
    idx_t rowCount = duckdb_row_count(&res);
    for (idx_t r = 0; r < rowCount; ++r)
    {
        QString san = getStringCell(&res, 0, r);
        if (san.isEmpty())
        {
            continue;
        }
        Move m = board.parseMove(san);
        if (!m.isLegal())
        {
            continue;
        }

        int cnt = duckdb_value_is_null(&res, 1, r) ? 0 : duckdb_value_int32(&res, 1, r);
        int w = duckdb_value_is_null(&res, 2, r) ? 0 : duckdb_value_int32(&res, 2, r);
        int d = duckdb_value_is_null(&res, 3, r) ? 0 : duckdb_value_int32(&res, 3, r);
        int b = duckdb_value_is_null(&res, 4, r) ? 0 : duckdb_value_int32(&res, 4, r);
        int elo = duckdb_value_is_null(&res, 5, r) ? 0 : duckdb_value_int32(&res, 5, r);
        int firstYr = duckdb_value_is_null(&res, 6, r) ? 0 : duckdb_value_int32(&res, 6, r);
        int lastYr = duckdb_value_is_null(&res, 7, r) ? 0 : duckdb_value_int32(&res, 7, r);
        int avgYr = duckdb_value_is_null(&res, 8, r) ? 0 : duckdb_value_int32(&res, 8, r);

        MoveData md;
        md.san = san;
        md.localsan = san;
        md.move = m;
        md.results.update(WhiteWin, static_cast<size_t>(qMax(0, w)));
        md.results.update(Draw, static_cast<size_t>(qMax(0, d)));
        md.results.update(BlackWin, static_cast<size_t>(qMax(0, b)));
        md.results.update(ResultUnknown, static_cast<size_t>(qMax(0, cnt - w - d - b)));
        if (elo > 0)
        {
            md.rating.update(elo, static_cast<size_t>(qMax(1, cnt)));
        }
        if (firstYr > 0)
        {
            md.year.update(firstYr, 1);
            md.lastYear.update(firstYr, 1);
        }
        if (lastYr > 0)
        {
            md.year.update(lastYr, 1);
            md.lastYear.update(lastYr, 1);
        }
        if (avgYr > 0 && cnt > 2)
        {
            md.year.update(avgYr, static_cast<size_t>(cnt - 2));
            md.lastYear.update(avgYr, static_cast<size_t>(cnt - 2));
        }

                moves.insert(m, md);
        totalGames += static_cast<unsigned int>(cnt);
    }

    duckdb_destroy_result(&res);
    return totalGames;
}
