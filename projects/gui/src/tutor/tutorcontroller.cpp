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

#include "tutor/tutorcontroller.h"

#include <QColor>
#include <QTimer>
#include <board/board.h>
#include <board/boardfactory.h>
#include <chessgame.h>
#include <chessplayer.h>
#include <enginemanager.h>
#include "boardview/boardscene.h"
#include "chessclock.h"
#include "cutechessapp.h"
#include "gameviewer.h"
#include "tutor/llmclient.h"
#include "tutor/tutorengine.h"
#include "tutor/tutorpromptbuilder.h"
#include "tutor/tutorwidget.h"

namespace {

QColor rankArrowColor(int rank)
{
	switch (rank)
	{
	case 1: return QColor(0x2e, 0x7d, 0x32); // Green
	case 2: return QColor(0x15, 0x65, 0xc0); // Blue
	case 3: return QColor(0xef, 0x6c, 0x00); // Amber/Orange
	default: return QColor(0x61, 0x61, 0x61);
	}
}

QString formatProviderLabel(const TutorSettings& ts)
{
	if (ts.llmProvider == QLatin1String("gemini"))
		return TutorController::tr("Coach (Gemini · %1)").arg(ts.geminiModel);
	if (ts.llmProvider == QLatin1String("claude"))
		return TutorController::tr("Coach (Claude · %1)").arg(ts.claudeModel);
	return TutorController::tr("Coach (Ollama · %1)").arg(ts.ollamaModel);
}

} // anonymous namespace

TutorController::TutorController(TutorWidget* widget, QObject* parent)
	: QObject(parent),
	  m_widget(widget),
	  m_engine(new TutorEngine(this)),
	  m_llm(new LlmClient(this)),
	  m_shadowBoard(nullptr),
	  m_gameFinished(false),
	  m_activeLlmRequestId(0),
	  m_selectedRank(0),
	  m_awaitingCommentary(false),
	  m_llmGotFirstChunk(false),
	  m_sawThinkingActivity(false),
	  m_llmElapsedTimer(new QTimer(this))
{
	m_llmElapsedTimer->setInterval(1000);
	connect(m_llmElapsedTimer, &QTimer::timeout,
		this, &TutorController::onLlmElapsedTick);
	for (int i = 0; i < 2; ++i)
	{
		m_timeControlInfinite[i] = true;
		m_lastKnownTimeMs[i] = 0;
		m_clockEverStarted[i] = false;
	}
	const TutorSettings ts = TutorSettings::load();
	m_widget->setAutoAnalyzeEnabled(ts.autoAnalyze);
	m_widget->setShowArrowsEnabled(ts.showHintArrows);
	m_widget->setThinkingMode(ts.thinkingMode);

	connect(m_widget, &TutorWidget::analyzeRequested,
		this, &TutorController::onAnalyzeRequested);
	connect(m_widget, &TutorWidget::stopRequested,
		this, &TutorController::onStopRequested);
	connect(m_widget, &TutorWidget::autoAnalyzeToggled,
		this, &TutorController::onAutoAnalyzeToggled);
	connect(m_widget, &TutorWidget::showArrowsToggled,
		this, &TutorController::onShowArrowsToggled);
	connect(m_widget, &TutorWidget::thinkingModeChanged,
		this, &TutorController::onThinkingModeChanged);
	connect(m_widget, &TutorWidget::saveCommentRequested,
		this, &TutorController::onSaveCommentClicked);
	connect(m_widget, &TutorWidget::candidateSelected,
		this, &TutorController::onCandidateSelected);
	connect(m_widget, &TutorWidget::playCandidateRequested,
		this, &TutorController::onPlayCandidateRequested);
	connect(m_widget, &TutorWidget::chatQuestionSubmitted,
		this, &TutorController::onChatQuestionSubmitted);

	connect(m_engine, &TutorEngine::candidatesUpdated,
		this, &TutorController::onCandidatesUpdated);
	connect(m_engine, &TutorEngine::analysisFinished,
		this, &TutorController::onAnalysisFinished);
	connect(m_engine, &TutorEngine::errorOccurred,
		this, &TutorController::onEngineError);
	connect(m_engine, &TutorEngine::debugMessage,
		this, &TutorController::debugMessage);

	connect(m_llm, &LlmClient::chunkReceived,
		this, &TutorController::onLlmChunk);
	connect(m_llm, &LlmClient::thinkingActivity,
		this, &TutorController::onLlmThinkingActivity);
	connect(m_llm, &LlmClient::responseFinished,
		this, &TutorController::onLlmFinished);
	connect(m_llm, &LlmClient::errorOccurred,
		this, &TutorController::onLlmError);
	connect(m_llm, &LlmClient::debugMessage,
		this, &TutorController::debugMessage);
}

TutorController::~TutorController()
{
	shutdown();
	delete m_shadowBoard;
	m_shadowBoard = nullptr;
}

void TutorController::shutdown()
{
	cancelCurrentWork();
	m_engine->stopEngine();
}

void TutorController::detachGame()
{
	cancelCurrentWork();

	if (m_game)
		disconnect(m_game, nullptr, this, nullptr);
	for (int i = 0; i < 2; ++i)
	{
		if (m_trackedPlayers[i])
			disconnect(m_trackedPlayers[i], nullptr, this, nullptr);
		m_trackedPlayers[i] = nullptr;
		m_timeControlInfinite[i] = true;
		m_lastKnownTimeMs[i] = 0;
		m_clockEverStarted[i] = false;
	}
	if (m_viewer && m_viewer->boardScene())
		m_viewer->boardScene()->clearHintArrows();

	m_game = nullptr;
	m_viewer = nullptr;
	m_haConfig = HaGameConfig();
	m_variant.clear();
	m_history.clear();
	m_conversation.clear();
	m_gameFinished = false;
	delete m_shadowBoard;
	m_shadowBoard = nullptr;

	m_widget->clearCandidates();
	m_widget->setCanPlayCandidate(false);
	m_widget->setStatus(tr("No active game"));
}

void TutorController::attachGame(ChessGame* game,
				 PgnGame* pgn,
				 const HaGameConfig& haConfig,
				 GameViewer* viewer)
{
	detachGame();
	if (!game || !pgn || !viewer)
		return;

	m_game = game;
	m_viewer = viewer;
	m_haConfig = haConfig;
	m_gameFinished = game->isFinished();

	// Note: caller (MainWindow::setCurrentGame) holds lockCurrentGame().
	syncShadowBoardFromPgn(pgn);
	for (int i = 0; i < 2; ++i)
	{
		ChessPlayer* player = game->player(Chess::Side::Type(i));
		m_trackedPlayers[i] = player;
		if (player && player->timeControl())
		{
			m_timeControlInfinite[i] = player->timeControl()->isInfinite();
			m_lastKnownTimeMs[i] = m_timeControlInfinite[i]
				? 0
				: player->timeControl()->activeTimeLeft();
		}
		if (player)
		{
			connect(player, &ChessPlayer::startedThinking,
				this, [this, i](int timeLeft) {
					onPlayerStartedThinking(i, timeLeft);
				}, Qt::QueuedConnection);
		}
	}

	connect(game, &ChessGame::moveMade,
		this, &TutorController::onGameMoveMade,
		Qt::QueuedConnection);
	connect(game, &ChessGame::fenChanged,
		this, &TutorController::onGameFenChanged,
		Qt::QueuedConnection);
	connect(game, &ChessGame::started,
		this, &TutorController::onGameStarted,
		Qt::QueuedConnection);
	connect(game, &ChessGame::finished,
		this, &TutorController::onGameFinished,
		Qt::QueuedConnection);

	onSettingsChanged();
	updateTurnState(m_haConfig.isAnyEnabled());
}

void TutorController::syncShadowBoardFromPgn(PgnGame* pgn)
{
	delete m_shadowBoard;
	m_shadowBoard = pgn->createBoard();
	m_variant = pgn->variant().isEmpty() ? QStringLiteral("standard") : pgn->variant();
	m_history = pgn->moves();
}

void TutorController::onSettingsChanged()
{
	const TutorSettings ts = TutorSettings::load();
	m_widget->setAutoAnalyzeEnabled(ts.autoAnalyze);
	m_widget->setShowArrowsEnabled(ts.showHintArrows);
	m_widget->setThinkingMode(ts.thinkingMode);
	updateBoardArrows();
}

void TutorController::cancelCurrentWork()
{
	m_awaitingCommentary = false;
	m_activeLlmRequestId = 0;
	m_selectedRank = 0;
	m_candidates.clear();
	stopLlmWaitTimer();
	m_engine->cancelAnalysis();
	m_llm->cancel();
	m_widget->setStreaming(false);
	if (m_viewer && m_viewer->boardScene())
		m_viewer->boardScene()->clearHintArrows();
}

bool TutorController::isHaTurn() const
{
	if (!m_shadowBoard || m_gameFinished)
		return false;
	const Chess::Side side = m_shadowBoard->sideToMove();
	if (side.isNull())
		return false;
	return m_haConfig.enabled[side];
}

bool TutorController::canHumanMoveNow() const
{
	if (!m_game || !m_shadowBoard || m_gameFinished)
		return false;
	const Chess::Side side = m_shadowBoard->sideToMove();
	if (side.isNull())
		return false;
	ChessPlayer* player = m_game->player(side);
	return player && player->isHuman();
}

void TutorController::updateTurnState(bool allowAutoAnalyze)
{
	m_widget->clearCandidates();
	m_conversation.clear();

	if (!m_shadowBoard)
	{
		m_widget->setCanPlayCandidate(false);
		m_widget->setStatus(tr("Idle"));
		return;
	}

	if (m_gameFinished)
	{
		m_widget->setCanPlayCandidate(false);
		m_widget->setStatus(tr("Game finished"));
		return;
	}

	const bool canPlay = canHumanMoveNow();
	m_widget->setCanPlayCandidate(canPlay);

	const QString opening = (m_variant == QLatin1String("standard"))
		? TutorPromptBuilder::detectOpening(m_history)
		: QString();
	m_widget->resetTranscript(currentPositionHeader(), opening);

	if (allowAutoAnalyze && isHaTurn() && m_widget->autoAnalyzeEnabled())
	{
		onAnalyzeRequested();
	}
	else if (isHaTurn())
	{
		m_widget->setStatus(tr("Your move (click Analyze for coaching)"));
	}
	else if (m_haConfig.isAnyEnabled())
	{
		m_widget->setStatus(tr("Waiting for opponent..."));
	}
	else
	{
		m_widget->setStatus(tr("Ready (click Analyze to inspect position)"));
	}
}

QString TutorController::currentPositionHeader() const
{
	if (!m_shadowBoard)
		return QString();
	const int moveNum = (m_history.size() / 2) + 1;
	const QString side = (m_shadowBoard->sideToMove() == Chess::Side::Black)
		? tr("Black to move")
		: tr("White to move");
	return tr("Move %1 — %2").arg(moveNum).arg(side);
}

void TutorController::onGameMoveMade(const Chess::GenericMove& move,
				     const QString& sanString,
				     const QString& comment)
{
	cancelCurrentWork();

	if (m_shadowBoard)
	{
		const Chess::Move m = m_shadowBoard->moveFromGenericMove(move);
		if (!m.isNull() && m_shadowBoard->isLegalMove(m))
			m_shadowBoard->makeMove(m);
	}

	PgnGame::MoveData md;
	md.move = move;
	md.moveString = sanString;
	md.comment = comment;
	m_history.append(md);

	updateTurnState(true);
}

void TutorController::onGameFenChanged(const QString& fenString)
{
	// Ignore redundant startup fenChanged emitted right after initialized().
	if (m_history.isEmpty() && m_shadowBoard && m_shadowBoard->fenString() == fenString)
		return;

	cancelCurrentWork();
	m_history.clear();
	if (m_shadowBoard)
		m_shadowBoard->setFenString(fenString);
	updateTurnState(true);
}

void TutorController::onGameStarted(ChessGame* game)
{
	if (!game || game != m_game)
		return;
	for (int i = 0; i < 2; ++i)
	{
		ChessPlayer* player = game->player(Chess::Side::Type(i));
		if (player && player->timeControl())
		{
			m_timeControlInfinite[i] = player->timeControl()->isInfinite();
			if (!m_timeControlInfinite[i])
				m_lastKnownTimeMs[i] = qMax(0, player->timeControl()->activeTimeLeft());
		}
	}
}

void TutorController::onGameFinished(ChessGame* game, Chess::Result result)
{
	Q_UNUSED(game);
	Q_UNUSED(result);
	m_gameFinished = true;
	cancelCurrentWork();
	m_widget->setCanPlayCandidate(false);
	m_widget->setStatus(tr("Game finished"));
}

void TutorController::onPlayerStartedThinking(int sideIndex, int timeLeftMs)
{
	if (sideIndex < 0 || sideIndex > 1)
		return;
	m_clockEverStarted[sideIndex] = true;
	if (!m_timeControlInfinite[sideIndex])
		m_lastKnownTimeMs[sideIndex] = qMax(0, timeLeftMs);
}

QString TutorController::pendingPlaceholderForMode(const QString& mode, qint64 elapsedSecs) const
{
	QString base;
	if (m_sawThinkingActivity)
	{
		if (mode == QLatin1String("low") || mode == QLatin1String("medium") || mode == QLatin1String("high"))
			base = tr("Thinking (%1)").arg(mode);
		else
			base = tr("Thinking");
	}
	else if (mode == QLatin1String("off"))
	{
		base = tr("Generating commentary");
	}
	else if (mode == QLatin1String("low") || mode == QLatin1String("medium") || mode == QLatin1String("high"))
	{
		base = tr("Thinking (%1)").arg(mode);
	}
	else
	{
		base = tr("Thinking");
	}

	if (elapsedSecs >= 0)
		return QStringLiteral("%1... (%2s)").arg(base).arg(elapsedSecs);
	return QStringLiteral("%1...").arg(base);
}

void TutorController::startLlmWaitTimer(const QString& statusLabel, const QString& mode)
{
	m_llmGotFirstChunk = false;
	m_sawThinkingActivity = false;
	m_llmWaitLabel = statusLabel;
	m_llmWaitMode = mode;
	m_llmElapsed.start();
	m_llmElapsedTimer->start();
	m_widget->setPendingPlaceholder(pendingPlaceholderForMode(mode));
	m_widget->setStatus(QStringLiteral("%1...").arg(statusLabel));
}

void TutorController::stopLlmWaitTimer()
{
	m_llmElapsedTimer->stop();
	m_llmWaitLabel.clear();
	m_llmWaitMode.clear();
	m_sawThinkingActivity = false;
}

void TutorController::onLlmElapsedTick()
{
	if (m_activeLlmRequestId == 0 || m_llmGotFirstChunk)
	{
		stopLlmWaitTimer();
		return;
	}
	const qint64 secs = m_llmElapsed.elapsed() / 1000;
	m_widget->setPendingPlaceholder(pendingPlaceholderForMode(m_llmWaitMode, secs));
	m_widget->setStatus(QStringLiteral("%1 (%2s)...").arg(m_llmWaitLabel).arg(secs));
}

int TutorController::currentRemainingMs(Chess::Side side, bool& isInfinite) const
{
	if (side.isNull())
	{
		isInfinite = true;
		return 0;
	}

	const int idx = side;
	if (ChessClock* clock = m_viewer ? m_viewer->chessClock(side) : nullptr)
	{
		if (clock->isInfinite())
		{
			isInfinite = true;
			return 0;
		}
		isInfinite = false;
		const int clockMs = clock->remainingTimeMs();
		if (clockMs > 0)
			return clockMs;
		if (m_lastKnownTimeMs[idx] > 0)
			return m_lastKnownTimeMs[idx];
		// Before any turn has started, don't mistake an uninitialized 0 clock for low time.
		if (!m_clockEverStarted[idx])
		{
			isInfinite = true;
			return 0;
		}
		return 0;
	}

	isInfinite = m_timeControlInfinite[idx];
	return isInfinite ? 0 : m_lastKnownTimeMs[idx];
}

bool TutorController::queryHumanTimeBudget(int configuredMoveTimeMs,
					   int& effectiveMoveTimeMs,
					   bool& wasClamped) const
{
	effectiveMoveTimeMs = configuredMoveTimeMs;
	wasClamped = false;

	if (!m_shadowBoard)
		return true;

	bool isInfinite = true;
	const int remainingMs = currentRemainingMs(m_shadowBoard->sideToMove(), isInfinite);
	const int clamped = clampAdvisorMoveTimeMs(configuredMoveTimeMs, remainingMs, isInfinite);
	if (clamped < 0)
		return false;

	effectiveMoveTimeMs = clamped;
	wasClamped = (!isInfinite && configuredMoveTimeMs > 0 && clamped < configuredMoveTimeMs);
	return true;
}

EngineConfiguration TutorController::resolveAdvisorConfig() const
{
	if (m_shadowBoard)
	{
		const Chess::Side side = m_shadowBoard->sideToMove();
		if (!side.isNull() && !m_haConfig.advisorConfig[side].command().trimmed().isEmpty())
			return m_haConfig.advisorConfig[side];
	}
	// If either HA side selected an explicit advisor engine, allow reusing it for manual Analyze.
	for (int i = 0; i < 2; ++i)
	{
		if (!m_haConfig.advisorConfig[i].command().trimmed().isEmpty())
			return m_haConfig.advisorConfig[i];
	}

	const TutorSettings ts = TutorSettings::load();
	EngineManager* em = CuteChessApplication::instance()->engineManager();
	if (em)
	{
		if (!ts.advisorEngineName.isEmpty())
		{
			for (int i = 0; i < em->engineCount(); ++i)
			{
				const EngineConfiguration cfg = em->engineAt(i);
				if (cfg.name() == ts.advisorEngineName && cfg.protocol() == QLatin1String("uci"))
					return cfg;
			}
		}
		for (int i = 0; i < em->engineCount(); ++i)
		{
			const EngineConfiguration cfg = em->engineAt(i);
			if (cfg.protocol() == QLatin1String("uci"))
				return cfg;
		}
	}

	return EngineConfiguration();
}

bool TutorController::ensureEngineStarted(QString* errorOut)
{
	const EngineConfiguration cfg = resolveAdvisorConfig();
	if (cfg.command().trimmed().isEmpty())
	{
		if (errorOut)
			*errorOut = tr("No UCI advisor engine configured. Add an engine in Settings -> Engines or select one in Settings -> Tutor (HA).");
		return false;
	}

	const TutorSettings ts = TutorSettings::load();
	if (m_engine->isRunning()
	&&  m_engine->configuration().command() == cfg.command()
	&&  m_engine->configuration().arguments() == cfg.arguments())
		return true;

	return m_engine->start(cfg, ts.multiPv, ts.advisorThreads, errorOut);
}

void TutorController::onAnalyzeRequested()
{
	if (!m_shadowBoard)
		return;

	cancelCurrentWork();
	m_widget->clearCandidates();
	m_conversation.clear();

	const QString opening = (m_variant == QLatin1String("standard"))
		? TutorPromptBuilder::detectOpening(m_history)
		: QString();
	m_widget->resetTranscript(currentPositionHeader(), opening);

	QString err;
	if (!ensureEngineStarted(&err))
	{
		m_widget->setStatus(tr("Advisor engine unavailable"), true);
		m_widget->appendSystemNotice(err, true);
		return;
	}

	const TutorSettings ts = TutorSettings::load();
	m_widget->setThinkingMode(ts.thinkingMode);
	int effectiveMoveTimeMs = ts.moveTimeMs;
	bool wasClamped = false;
	if (!queryHumanTimeBudget(ts.moveTimeMs, effectiveMoveTimeMs, wasClamped))
	{
		m_widget->setStatus(tr("Low clock (< 2s) — HA paused so you can move!"), true);
		return;
	}

	m_awaitingCommentary = true;
	m_widget->setStreaming(true);
	if (wasClamped)
		m_widget->setStatus(tr("Analyzing top %1 moves (clamped to %2s)...")
			.arg(ts.multiPv)
			.arg(double(effectiveMoveTimeMs) / 1000.0, 0, 'f', 1));
	else if (effectiveMoveTimeMs > 0)
		m_widget->setStatus(tr("Analyzing top %1 moves (%2s max)...")
			.arg(ts.multiPv)
			.arg(double(effectiveMoveTimeMs) / 1000.0, 0, 'f', 1));
	else
		m_widget->setStatus(tr("Analyzing top %1 moves...").arg(ts.multiPv));

	m_engine->analyzePosition(m_shadowBoard->fenString(),
				  m_variant,
				  m_history,
				  ts.searchDepth,
				  effectiveMoveTimeMs,
				  ts.multiPv);
}

void TutorController::onStopRequested()
{
	m_awaitingCommentary = false;
	m_activeLlmRequestId = 0;
	stopLlmWaitTimer();
	m_engine->cancelAnalysis();
	m_llm->cancel();
	m_widget->setStreaming(false);
	m_widget->setStatus(tr("Stopped"));
}

void TutorController::onAutoAnalyzeToggled(bool enabled)
{
	TutorSettings ts = TutorSettings::load();
	ts.autoAnalyze = enabled;
	ts.save();
}

void TutorController::onShowArrowsToggled(bool enabled)
{
	TutorSettings ts = TutorSettings::load();
	ts.showHintArrows = enabled;
	ts.save();
	updateBoardArrows();
}

void TutorController::onThinkingModeChanged(const QString& mode)
{
	TutorSettings ts = TutorSettings::load();
	ts.thinkingMode = mode;
	ts.save();
}

void TutorController::onSaveCommentClicked()
{
	const QString commentary = m_widget->latestCommentary().trimmed();
	if (!commentary.isEmpty())
		emit saveCommentRequested(commentary);
}

void TutorController::onCandidateSelected(int rank)
{
	m_selectedRank = rank;
	if (m_viewer && m_viewer->boardScene())
		m_viewer->boardScene()->highlightHintArrow(rank);
}

void TutorController::onPlayCandidateRequested(int index)
{
	if (!m_viewer || !m_viewer->boardScene() || !m_shadowBoard)
		return;
	if (index < 0 || index >= m_candidates.size())
		return;
	if (!canHumanMoveNow())
		return;

	// Ensure user is viewing the live game position before executing a candidate.
	if (m_viewer->board()->fenString() != m_shadowBoard->fenString())
	{
		m_widget->setStatus(tr("Jump to the latest move to play a suggestion"), true);
		return;
	}

	const TutorCandidate& c = m_candidates.at(index);
	if (!m_viewer->boardScene()->playSuggestedMove(c.genericMove))
		m_widget->setStatus(tr("Could not play move %1").arg(c.sanMove), true);
}

void TutorController::updateBoardArrows()
{
	if (!m_viewer || !m_viewer->boardScene())
		return;

	if (!m_widget->showArrowsEnabled() || m_candidates.isEmpty() || m_gameFinished)
	{
		m_viewer->boardScene()->clearHintArrows();
		return;
	}

	QList<BoardScene::HintArrow> arrows;
	for (const auto& c : m_candidates)
	{
		if (!c.genericMove.sourceSquare().isValid() || !c.genericMove.targetSquare().isValid())
			continue;
		BoardScene::HintArrow a;
		a.source = c.genericMove.sourceSquare();
		a.target = c.genericMove.targetSquare();
		a.rank = c.rank;
		a.color = rankArrowColor(c.rank);
		a.highlighted = (m_selectedRank > 0 && c.rank == m_selectedRank);
		arrows.append(a);
	}
	m_viewer->boardScene()->setHintArrows(arrows);
}

void TutorController::onCandidatesUpdated(int requestId, const QList<TutorCandidate>& candidates)
{
	Q_UNUSED(requestId);
	m_candidates = candidates;
	m_widget->setCandidates(candidates);
	if (!candidates.isEmpty())
	{
		m_widget->setStatus(tr("Analyzing... (depth %1)").arg(candidates.first().depth));
		updateBoardArrows();
	}
}

void TutorController::onAnalysisFinished(int requestId, const QList<TutorCandidate>& candidates)
{
	Q_UNUSED(requestId);
	m_candidates = candidates;
	m_widget->setCandidates(candidates);
	updateBoardArrows();

	if (candidates.isEmpty())
	{
		m_awaitingCommentary = false;
		m_widget->setStreaming(false);
		m_widget->setStatus(tr("No legal moves found"));
		return;
	}

	if (m_awaitingCommentary)
	{
		m_awaitingCommentary = false;
		bool isInfinite = true;
		const int remainingMs = m_shadowBoard
			? currentRemainingMs(m_shadowBoard->sideToMove(), isInfinite)
			: 0;
		if (!isInfinite && remainingMs <= 2000)
		{
			m_widget->setStreaming(false);
			m_widget->setStatus(tr("Top moves ready (low time — LLM skipped)"));
			return;
		}
		startCommentaryForCandidates(candidates);
	}
	else
	{
		m_widget->setStreaming(false);
		m_widget->setStatus(tr("Analysis ready"));
	}
}

void TutorController::startCommentaryForCandidates(const QList<TutorCandidate>& candidates)
{
	if (!m_shadowBoard)
		return;

	const TutorSettings ts = TutorSettings::load();
	const QString opening = (m_variant == QLatin1String("standard"))
		? TutorPromptBuilder::detectOpening(m_history)
		: QString();

	m_conversation.clear();
	m_conversation.append({
		QStringLiteral("system"),
		TutorPromptBuilder::buildSystemPrompt(ts.skillLevel, ts.customSystemPrompt)
	});
	m_conversation.append({
		QStringLiteral("user"),
		TutorPromptBuilder::buildInitialUserPrompt(
			m_shadowBoard->fenString(),
			m_shadowBoard->sideToMove(),
			m_history,
			opening,
			candidates)
	});

	const QString providerLabel = formatProviderLabel(ts);

	m_widget->setStreaming(true);
	m_widget->setPendingPlaceholder(pendingPlaceholderForMode(ts.thinkingMode));
	m_widget->beginAssistantMessage(providerLabel);

	m_activeLlmRequestId = m_llm->sendChat(ts, m_conversation);
	if (m_activeLlmRequestId != 0)
	{
		const QString label = (ts.thinkingMode == QLatin1String("off"))
			? tr("Top %1 ready · Generating commentary").arg(candidates.size())
			: tr("Top %1 ready · Coach thinking").arg(candidates.size());
		startLlmWaitTimer(label, ts.thinkingMode);
	}
}

void TutorController::onChatQuestionSubmitted(const QString& question)
{
	if (!m_shadowBoard)
		return;

	const TutorSettings ts = TutorSettings::load();

	// If the user asks a question before any initial commentary exists, seed grounded context.
	if (m_conversation.isEmpty())
	{
		const QString opening = (m_variant == QLatin1String("standard"))
			? TutorPromptBuilder::detectOpening(m_history)
			: QString();
		m_conversation.append({
			QStringLiteral("system"),
			TutorPromptBuilder::buildSystemPrompt(ts.skillLevel, ts.customSystemPrompt)
		});
		if (!m_candidates.isEmpty())
		{
			m_conversation.append({
				QStringLiteral("user"),
				TutorPromptBuilder::buildInitialUserPrompt(
					m_shadowBoard->fenString(),
					m_shadowBoard->sideToMove(),
					m_history,
					opening,
					m_candidates)
			});
			m_conversation.append({
				QStringLiteral("assistant"),
				tr("I have the engine's top %1 candidates ready. Ask me anything about them or your own idea!").arg(m_candidates.size())
			});
		}
		else
		{
			QString ctx = QStringLiteral("Current position FEN: %1\nMoves so far: %2\n").arg(
				m_shadowBoard->fenString(),
				TutorPromptBuilder::formatPgnMoves(m_history));
			if (!opening.isEmpty())
				ctx += QStringLiteral("Opening (ECO): %1\n").arg(opening);
			m_conversation.append({ QStringLiteral("system"), ctx });
		}
	}

	m_awaitingCommentary = false;
	m_llm->cancel();

	m_widget->appendUserMessage(question);
	m_conversation.append({ QStringLiteral("user"), question });

	const QString providerLabel = formatProviderLabel(ts);

	m_widget->setStreaming(true);
	m_widget->setPendingPlaceholder(pendingPlaceholderForMode(ts.thinkingMode));
	m_widget->beginAssistantMessage(providerLabel);

	m_activeLlmRequestId = m_llm->sendChat(ts, m_conversation);
	if (m_activeLlmRequestId != 0)
	{
		const QString label = (ts.thinkingMode == QLatin1String("off"))
			? tr("Generating answer")
			: tr("Coach thinking");
		startLlmWaitTimer(label, ts.thinkingMode);
	}
}

void TutorController::onEngineError(const QString& message)
{
	m_awaitingCommentary = false;
	m_widget->setStreaming(false);
	m_widget->setStatus(tr("Engine error"), true);
	m_widget->appendSystemNotice(message, true);
}

void TutorController::onLlmThinkingActivity(int requestId)
{
	if (requestId != m_activeLlmRequestId || m_llmGotFirstChunk)
		return;
	if (!m_sawThinkingActivity)
	{
		m_sawThinkingActivity = true;
		const qint64 secs = m_llmElapsed.isValid() ? (m_llmElapsed.elapsed() / 1000) : -1;
		m_widget->setPendingPlaceholder(pendingPlaceholderForMode(m_llmWaitMode, secs));
	}
}

void TutorController::onLlmChunk(int requestId, const QString& deltaText)
{
	if (requestId != m_activeLlmRequestId)
		return;
	if (!m_llmGotFirstChunk)
	{
		m_llmGotFirstChunk = true;
		stopLlmWaitTimer();
		m_widget->setStatus(tr("Coach writing..."));
	}
	m_widget->appendAssistantDelta(deltaText);
}

void TutorController::onLlmFinished(int requestId, const QString& fullText)
{
	if (requestId != m_activeLlmRequestId)
		return;
	m_activeLlmRequestId = 0;
	stopLlmWaitTimer();
	m_widget->setStreaming(false);
	m_widget->finishAssistantMessage();
	if (!fullText.trimmed().isEmpty())
		m_conversation.append({ QStringLiteral("assistant"), fullText });

	const LlmUsageStats stats = m_llm->lastUsageStats();
	QString status = tr("Ready · %1s (TTFT %2s)")
		.arg(double(stats.totalMs) / 1000.0, 0, 'f', 1)
		.arg(double(stats.ttftMs) / 1000.0, 0, 'f', 1);
	if (stats.hasThoughtCount)
		status = tr("Ready · %1s (TTFT %2s · %3 thought tokens)")
			.arg(double(stats.totalMs) / 1000.0, 0, 'f', 1)
			.arg(double(stats.ttftMs) / 1000.0, 0, 'f', 1)
			.arg(stats.thoughtTokens);
	m_widget->setStatus(status);
}

void TutorController::onLlmError(int requestId, const QString& errorMessage)
{
	if (requestId != m_activeLlmRequestId)
		return;
	m_activeLlmRequestId = 0;
	stopLlmWaitTimer();
	m_widget->setStreaming(false);
	m_widget->setStatus(tr("LLM error"), true);
	m_widget->appendSystemNotice(errorMessage, true);
}
