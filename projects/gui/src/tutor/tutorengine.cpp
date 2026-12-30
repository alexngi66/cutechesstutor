/*
    This file is part of Cute Chess.

    Cute Chess is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Cute Chess is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Cute Chess.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "tutor/tutorengine.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <board/board.h>
#include <board/boardfactory.h>
#include <engineoption.h>
#include "tutor/tutorpromptbuilder.h"

namespace {

constexpr int kMaxPvPlies = 8;

bool isInfoKeyword(const QString& token)
{
	static const QStringList keywords = {
		QStringLiteral("depth"),
		QStringLiteral("seldepth"),
		QStringLiteral("time"),
		QStringLiteral("nodes"),
		QStringLiteral("pv"),
		QStringLiteral("multipv"),
		QStringLiteral("score"),
		QStringLiteral("currmove"),
		QStringLiteral("currmovenumber"),
		QStringLiteral("hashfull"),
		QStringLiteral("nps"),
		QStringLiteral("tbhits"),
		QStringLiteral("sbhits"),
		QStringLiteral("cpuload"),
		QStringLiteral("string"),
		QStringLiteral("refutation"),
		QStringLiteral("currline"),
		QStringLiteral("wdl")
	};
	return keywords.contains(token);
}

} // anonymous namespace

TutorEngine::TutorEngine(QObject* parent)
	: QObject(parent),
	  m_process(nullptr),
	  m_state(Stopped),
	  m_board(nullptr),
	  m_currentMultiPv(3),
	  m_currentThreads(2),
	  m_nextRequestId(1),
	  m_activeRequestId(0),
	  m_pendingEmitCancelled(false),
	  m_stopSent(false),
	  m_uciChess960Sent(false)
{
}

TutorEngine::~TutorEngine()
{
	stopEngine();
	delete m_board;
	m_board = nullptr;
}

bool TutorEngine::isRunning() const
{
	return m_process && m_process->state() != QProcess::NotRunning && m_state != Stopped;
}

EngineConfiguration TutorEngine::configuration() const
{
	return m_config;
}

bool TutorEngine::start(const EngineConfiguration& config,
			int multiPv,
			int threads,
			QString* error)
{
	stopEngine();

	QString cmd = config.command().trimmed();
	if (cmd.isEmpty())
	{
		if (error)
			*error = tr("Empty advisor engine command.");
		return false;
	}

	QProcess* proc = new QProcess(this);
	const QString workDir = config.workingDirectory();
	if (workDir.isEmpty())
	{
		proc->setWorkingDirectory(QDir::tempPath());
		QFileInfo cmdInfo(cmd);
		if (cmdInfo.isFile())
			cmd = cmdInfo.absoluteFilePath();
	}
	else
		proc->setWorkingDirectory(workDir);

#ifdef Q_OS_WIN32
	if (!QFileInfo::exists(cmd) && !workDir.isEmpty())
	{
		if (!workDir.endsWith('\\') && !workDir.endsWith('/'))
			cmd.prepend('/');
		cmd.prepend(workDir);
		cmd = QDir::toNativeSeparators(cmd);
	}
#endif

	connect(proc, &QProcess::readyReadStandardOutput,
		this, &TutorEngine::onReadyReadStandardOutput);
	connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
		this, &TutorEngine::onProcessFinished);
	connect(proc, &QProcess::errorOccurred,
		this, &TutorEngine::onProcessError);

	proc->start(cmd, config.arguments());
	if (!proc->waitForStarted(5000))
	{
		if (error)
			*error = tr("Cannot start advisor engine: %1").arg(config.command());
		proc->disconnect(this);
		delete proc;
		return false;
	}

	m_process = proc;
	m_config = config;
	m_currentMultiPv = qBound(1, multiPv, 5);
	m_currentThreads = qBound(1, threads, 16);
	m_readBuffer.clear();
	m_candidates.clear();
	m_pendingRequest = AnalysisRequest();
	m_pendingEmitCancelled = false;
	m_stopSent = false;
	m_uciChess960Sent = false;
	m_state = Initializing;

	sendLine(QStringLiteral("uci"));
	return true;
}

void TutorEngine::stopEngine()
{
	m_pendingRequest = AnalysisRequest();
	m_pendingEmitCancelled = true;
	m_candidates.clear();

	if (!m_process)
	{
		m_state = Stopped;
		return;
	}

	QProcess* proc = m_process;
	m_process = nullptr;
	const State prevState = m_state;
	m_state = Stopping;

	proc->disconnect(this);
	if (proc->state() != QProcess::NotRunning)
	{
		if (prevState == Analyzing)
			proc->write("stop\n");
		proc->write("quit\n");
		proc->waitForBytesWritten(500);
		if (!proc->waitForFinished(1500))
		{
			proc->terminate();
			if (!proc->waitForFinished(500))
			{
				proc->kill();
				proc->waitForFinished(500);
			}
		}
	}

	delete proc;
	m_state = Stopped;
}

void TutorEngine::sendLine(const QString& line)
{
	if (!m_process || m_process->state() == QProcess::NotRunning)
		return;
	emit debugMessage(QStringLiteral("[HA->] %1").arg(line));
	m_process->write(line.toUtf8());
	m_process->write("\n");
}

void TutorEngine::applyOptions(int multiPv, int threads)
{
	for (const EngineOption* opt : m_config.options())
	{
		if (!opt)
			continue;
		const QString name = opt->name();
		if (name.compare(QLatin1String("MultiPV"), Qt::CaseInsensitive) == 0
		||  name.compare(QLatin1String("Threads"), Qt::CaseInsensitive) == 0
		||  name.compare(QLatin1String("Ponder"), Qt::CaseInsensitive) == 0)
			continue;

		const QVariant val = opt->value();
		QString valStr;
		if (val.typeId() == QMetaType::Bool)
			valStr = val.toBool() ? QStringLiteral("true") : QStringLiteral("false");
		else
			valStr = val.toString();

		if (!valStr.isEmpty())
			sendLine(QStringLiteral("setoption name %1 value %2").arg(name, valStr));
	}

	sendLine(QStringLiteral("setoption name MultiPV value %1").arg(multiPv));
	if (threads > 0)
		sendLine(QStringLiteral("setoption name Threads value %1").arg(threads));
	sendLine(QStringLiteral("setoption name Ponder value false"));
}

void TutorEngine::analyzePosition(const QString& fen,
				  const QString& variant,
				  const QVector<PgnGame::MoveData>& history,
				  int depth,
				  int moveTimeMs,
				  int multiPv)
{
	if (!isRunning())
		return;

	AnalysisRequest req;
	req.valid = true;
	req.requestId = m_nextRequestId++;
	req.fen = fen;
	req.variant = variant.isEmpty() ? QStringLiteral("standard") : variant;
	req.history = history;
	req.depth = depth;
	req.moveTimeMs = moveTimeMs;
	req.multiPv = qBound(1, multiPv, 5);

	m_pendingRequest = req;
	m_pendingEmitCancelled = false;

	if (m_state == Ready)
	{
		launchPendingAnalysis();
	}
	else if (m_state == Analyzing && !m_stopSent)
	{
		m_stopSent = true;
		sendLine(QStringLiteral("stop"));
	}
	// If Initializing or WaitingReady, launchPendingAnalysis() runs on readyok.
}

void TutorEngine::cancelAnalysis()
{
	m_pendingRequest = AnalysisRequest();
	m_pendingEmitCancelled = true;
	m_candidates.clear();

	if (m_state == Analyzing && !m_stopSent)
	{
		m_stopSent = true;
		sendLine(QStringLiteral("stop"));
	}
}

void TutorEngine::launchPendingAnalysis()
{
	if (!m_pendingRequest.valid || !isRunning())
		return;

	const AnalysisRequest req = m_pendingRequest;
	m_pendingRequest = AnalysisRequest();

	delete m_board;
	m_board = Chess::BoardFactory::create(req.variant);
	if (!m_board || !m_board->setFenString(req.fen))
	{
		delete m_board;
		m_board = nullptr;
		emit errorOccurred(tr("Invalid position FEN for advisor engine: %1").arg(req.fen));
		return;
	}

	if (req.multiPv != m_currentMultiPv)
	{
		m_currentMultiPv = req.multiPv;
		sendLine(QStringLiteral("setoption name MultiPV value %1").arg(m_currentMultiPv));
	}

	const bool isChess960 = (req.variant == QLatin1String("fischerandom"));
	if (isChess960 != m_uciChess960Sent)
	{
		m_uciChess960Sent = isChess960;
		sendLine(QStringLiteral("setoption name UCI_Chess960 value %1")
			 .arg(isChess960 ? QStringLiteral("true") : QStringLiteral("false")));
	}

	m_activeRequestId = req.requestId;
	m_activeVariant = req.variant;
	m_activeHistory = req.history;
	m_candidates.clear();
	m_pendingEmitCancelled = false;
	m_stopSent = false;
	m_state = Analyzing;

	sendLine(QStringLiteral("position fen %1").arg(req.fen));

	QString goCmd = QStringLiteral("go");
	if (req.depth > 0)
		goCmd += QStringLiteral(" depth %1").arg(req.depth);
	if (req.moveTimeMs > 0)
		goCmd += QStringLiteral(" movetime %1").arg(req.moveTimeMs);
	if (req.depth <= 0 && req.moveTimeMs <= 0)
		goCmd += QStringLiteral(" movetime 1500");

	sendLine(goCmd);
}

QList<TutorCandidate> TutorEngine::sortedCandidates() const
{
	QList<TutorCandidate> list;
	for (auto it = m_candidates.constBegin(); it != m_candidates.constEnd(); ++it)
		list.append(it.value());
	return list;
}

bool TutorEngine::parseInfoLine(const QString& line,
				const Chess::Board* board,
				TutorCandidate& outCandidate)
{
	if (!board || !line.startsWith(QLatin1String("info ")))
		return false;

	const QStringList tokens = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	if (tokens.size() < 4)
		return false;

	int rank = 1;
	int depth = 0;
	int scoreCp = 0;
	bool isMate = false;
	int mateIn = 0;
	bool hasScore = false;
	bool isBound = false;
	QStringList pvTokens;

	for (int i = 1; i < tokens.size(); ++i)
	{
		const QString& t = tokens.at(i);
		if (t == QLatin1String("string"))
			return false;
		if (t == QLatin1String("depth") && i + 1 < tokens.size())
		{
			depth = tokens.at(++i).toInt();
		}
		else if (t == QLatin1String("multipv") && i + 1 < tokens.size())
		{
			rank = qMax(1, tokens.at(++i).toInt());
		}
		else if (t == QLatin1String("score") && i + 2 < tokens.size())
		{
			const QString& kind = tokens.at(++i);
			if (kind == QLatin1String("cp"))
			{
				scoreCp = tokens.at(++i).toInt();
				isMate = false;
				hasScore = true;
			}
			else if (kind == QLatin1String("mate"))
			{
				mateIn = tokens.at(++i).toInt();
				isMate = true;
				hasScore = true;
			}
			if (i + 1 < tokens.size()
			&& (tokens.at(i + 1) == QLatin1String("upperbound")
			 || tokens.at(i + 1) == QLatin1String("lowerbound")))
			{
				isBound = true;
				++i;
			}
		}
		else if (t == QLatin1String("pv"))
		{
			while (i + 1 < tokens.size() && !isInfoKeyword(tokens.at(i + 1)))
				pvTokens.append(tokens.at(++i));
		}
	}

	if (isBound || !hasScore || pvTokens.isEmpty())
		return false;

	// Normalize score to White's point of view
	if (board->sideToMove() == Chess::Side::Black)
	{
		scoreCp = -scoreCp;
		mateIn = -mateIn;
	}

	// Convert PV moves from UCI coordinate notation to SAN on a board copy
	Chess::Board* copy = board->copy();
	if (!copy)
		return false;

	QString firstUci = pvTokens.first();
	QString firstSan;
	Chess::GenericMove firstGeneric;
	QStringList sanList;

	for (int i = 0; i < pvTokens.size() && i < kMaxPvPlies; ++i)
	{
		const QString& uci = pvTokens.at(i);
		const Chess::Move move = copy->moveFromString(uci);
		if (move.isNull() || !copy->isLegalMove(move))
			break;

		const QString san = copy->moveString(move, Chess::Board::StandardAlgebraic);
		if (i == 0)
		{
			firstSan = san;
			firstGeneric = copy->genericMove(move);
		}
		sanList.append(san);
		copy->makeMove(move);
	}
	delete copy;

	if (firstSan.isEmpty())
		return false;

	TutorCandidate c;
	c.rank = rank;
	c.depth = depth;
	c.scoreCp = scoreCp;
	c.isMate = isMate;
	c.mateIn = mateIn;
	c.uciMove = firstUci;
	c.sanMove = firstSan;
	c.pvSan = sanList.join(QLatin1Char(' '));
	c.genericMove = firstGeneric;
	outCandidate = c;
	return true;
}

void TutorEngine::handleLine(const QString& line)
{
	emit debugMessage(QStringLiteral("[HA<-] %1").arg(line));

	if (line == QLatin1String("uciok") && m_state == Initializing)
	{
		applyOptions(m_currentMultiPv, m_currentThreads);
		m_state = WaitingReady;
		sendLine(QStringLiteral("isready"));
		return;
	}

	if (line == QLatin1String("readyok") && m_state == WaitingReady)
	{
		m_state = Ready;
		if (m_pendingRequest.valid)
			launchPendingAnalysis();
		return;
	}

	if (m_state == Analyzing && line.startsWith(QLatin1String("info ")))
	{
		if (m_pendingEmitCancelled || !m_board)
			return;

		TutorCandidate c;
		if (!parseInfoLine(line, m_board, c))
			return;

		if (c.rank > m_currentMultiPv)
			return;

		if (m_activeVariant == QLatin1String("standard"))
			c.resultingOpening = TutorPromptBuilder::detectOpeningAfterMove(m_activeHistory, c.sanMove);

		m_candidates.insert(c.rank, c);
		emit candidatesUpdated(m_activeRequestId, sortedCandidates());
		return;
	}

	if (line.startsWith(QLatin1String("bestmove")))
	{
		const bool wasCancelled = m_pendingEmitCancelled;
		const int finishedId = m_activeRequestId;
		const QList<TutorCandidate> results = sortedCandidates();

		m_state = Ready;
		m_pendingEmitCancelled = false;
		m_stopSent = false;

		if (m_pendingRequest.valid)
		{
			launchPendingAnalysis();
			return;
		}

		if (!wasCancelled)
			emit analysisFinished(finishedId, results);
	}
}

void TutorEngine::onReadyReadStandardOutput()
{
	if (!m_process)
		return;

	m_readBuffer.append(m_process->readAllStandardOutput());
	while (true)
	{
		const int nlIdx = m_readBuffer.indexOf('\n');
		if (nlIdx < 0)
			break;
		const QString line = QString::fromUtf8(m_readBuffer.left(nlIdx)).trimmed();
		m_readBuffer.remove(0, nlIdx + 1);
		if (!line.isEmpty())
			handleLine(line);
	}
}

void TutorEngine::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	if (m_state == Stopping)
		return;

	const bool crashed = (exitStatus == QProcess::CrashExit);
	m_state = Stopped;
	if (crashed)
		emit errorOccurred(tr("Advisor engine crashed (exit code %1).").arg(exitCode));
}

void TutorEngine::onProcessError(QProcess::ProcessError error)
{
	if (m_state == Stopping)
		return;

	if (error == QProcess::FailedToStart || error == QProcess::Crashed)
	{
		m_state = Stopped;
		emit errorOccurred(tr("Advisor engine error: %1")
			.arg(m_process ? m_process->errorString() : tr("Unknown error")));
	}
}
