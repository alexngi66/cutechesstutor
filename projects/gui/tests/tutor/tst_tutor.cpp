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

#include <QtTest/QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <board/board.h>
#include <board/boardfactory.h>
#include <board/square.h>
#include <pgngame.h>

#include "tutor/llmclient.h"
#include "tutor/tutorengine.h"
#include "tutor/tutorpromptbuilder.h"
#include "tutor/tutortypes.h"

class tst_Tutor : public QObject
{
	Q_OBJECT

	private slots:
		void parseInfoLineWhite();
		void parseInfoLineBlackNormalized();
		void parseInfoLineMateAndBounds();
		void promptBuilderEcoAndFormat();
		void llmOllamaBodyAndChunk();
		void llmGeminiBodyAndSse();
		void llmClaudeBodySseAndModels();
		void clampAdvisorMoveTime();
};

void tst_Tutor::parseInfoLineWhite()
{
	QScopedPointer<Chess::Board> board(Chess::BoardFactory::create(QStringLiteral("standard")));
	QVERIFY(board->setFenString(board->defaultFenString()));

	TutorCandidate c1;
	const QString line1 = QStringLiteral(
		"info depth 18 seldepth 24 multipv 1 score cp 35 nodes 100000 nps 500000 pv e2e4 e7e5 g1f3 b8c6");
	QVERIFY(TutorEngine::parseInfoLine(line1, board.data(), c1));
	QCOMPARE(c1.rank, 1);
	QCOMPARE(c1.depth, 18);
	QCOMPARE(c1.scoreCp, 35);
	QVERIFY(!c1.isMate);
	QCOMPARE(c1.formattedScore(), QStringLiteral("+0.35"));
	QCOMPARE(c1.uciMove, QStringLiteral("e2e4"));
	QCOMPARE(c1.sanMove, QStringLiteral("e4"));
	QCOMPARE(c1.pvSan, QStringLiteral("e4 e5 Nf3 Nc6"));
	QCOMPARE(c1.genericMove.sourceSquare(), Chess::Square(4, 1));
	QCOMPARE(c1.genericMove.targetSquare(), Chess::Square(4, 3));

	TutorCandidate c2;
	const QString line2 = QStringLiteral(
		"info depth 18 multipv 2 score cp 28 pv d2d4 d7d5 c2c4");
	QVERIFY(TutorEngine::parseInfoLine(line2, board.data(), c2));
	QCOMPARE(c2.rank, 2);
	QCOMPARE(c2.sanMove, QStringLiteral("d4"));
	QCOMPARE(c2.pvSan, QStringLiteral("d4 d5 c4"));
}

void tst_Tutor::parseInfoLineBlackNormalized()
{
	QScopedPointer<Chess::Board> board(Chess::BoardFactory::create(QStringLiteral("standard")));
	// After 1. e4, Black is to move. Engine reports +25 from Black's POV -> -25 White POV.
	QVERIFY(board->setFenString(QStringLiteral("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1")));

	TutorCandidate c;
	const QString line = QStringLiteral(
		"info depth 16 multipv 1 score cp 25 pv c7c5 g1f3 d7d6");
	QVERIFY(TutorEngine::parseInfoLine(line, board.data(), c));
	QCOMPARE(c.scoreCp, -25);
	QCOMPARE(c.formattedScore(), QStringLiteral("-0.25"));
	QCOMPARE(c.sanMove, QStringLiteral("c5"));
	QCOMPARE(c.pvSan, QStringLiteral("c5 Nf3 d6"));
}

void tst_Tutor::parseInfoLineMateAndBounds()
{
	QScopedPointer<Chess::Board> board(Chess::BoardFactory::create(QStringLiteral("standard")));
	QVERIFY(board->setFenString(QStringLiteral("rnbqkbnr/pppp1ppp/8/4p3/6P1/5P2/PPPPP2P/RNBQKBNR b KQkq - 0 2")));

	TutorCandidate mate;
	const QString mateLine = QStringLiteral(
		"info depth 12 multipv 1 score mate 1 pv d8h4");
	QVERIFY(TutorEngine::parseInfoLine(mateLine, board.data(), mate));
	QVERIFY(mate.isMate);
	// Black mates in 1 -> -M1 from White's POV
	QCOMPARE(mate.mateIn, -1);
	QCOMPARE(mate.formattedScore(), QStringLiteral("-M1"));
	QCOMPARE(mate.sanMove, QStringLiteral("Qh4#"));

	TutorCandidate bound;
	const QString boundLine = QStringLiteral(
		"info depth 12 multipv 1 score cp 50 lowerbound pv d8h4");
	QVERIFY(!TutorEngine::parseInfoLine(boundLine, board.data(), bound));

	TutorCandidate strLine;
	QVERIFY(!TutorEngine::parseInfoLine(QStringLiteral("info string NNUE evaluation using nn"), board.data(), strLine));
}

void tst_Tutor::promptBuilderEcoAndFormat()
{
	QVector<PgnGame::MoveData> history;
	auto appendSan = [&](const QString& san) {
		PgnGame::MoveData md;
		md.moveString = san;
		history.append(md);
	};

	appendSan(QStringLiteral("e4"));
	appendSan(QStringLiteral("c5"));
	const QString sicilian = TutorPromptBuilder::detectOpening(history);
	QVERIFY(!sicilian.isEmpty());
	QVERIFY(sicilian.contains(QStringLiteral("Sicilian"), Qt::CaseInsensitive));

	const QString afterNf3 = TutorPromptBuilder::detectOpeningAfterMove(history, QStringLiteral("Nf3"));
	QVERIFY(!afterNf3.isEmpty());

	QCOMPARE(TutorPromptBuilder::formatPgnMoves(history), QStringLiteral("1. e4 c5"));

	TutorCandidate c1;
	c1.rank = 1;
	c1.depth = 16;
	c1.scoreCp = 30;
	c1.sanMove = QStringLiteral("Nf3");
	c1.pvSan = QStringLiteral("Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 a6");
	c1.resultingOpening = afterNf3;

	const QString prompt = TutorPromptBuilder::buildInitialUserPrompt(
		QStringLiteral("rnbqkbnr/pp1ppppp/8/2p5/4P3/8/PPPP1PPP/RNBQKBNR w KQkq c6 0 2"),
		Chess::Side::White,
		history,
		sicilian,
		{ c1 });

	QVERIFY(prompt.contains(QStringLiteral("Nf3")));
	QVERIFY(prompt.contains(QStringLiteral("Nf3 d6 d4 cxd4")));
	QVERIFY(!prompt.contains(QStringLiteral("Nxd4")));
	QVERIFY(prompt.contains(QStringLiteral("+0.30")));
	QVERIFY(prompt.contains(QStringLiteral("1. e4 c5")));
	QVERIFY(prompt.contains(QStringLiteral("Sicilian"), Qt::CaseInsensitive));

	const QString defaultBeginner = TutorPromptBuilder::buildSystemPrompt(QStringLiteral("Beginner"));
	QVERIFY(defaultBeginner.contains(QStringLiteral("beginner"), Qt::CaseInsensitive));
	QVERIFY(defaultBeginner.contains(QStringLiteral("Respond in English")));

	const QString customPrompt = QStringLiteral("Respond in French with chess history.");
	QCOMPARE(TutorPromptBuilder::buildSystemPrompt(QStringLiteral("Beginner"), customPrompt), customPrompt);
}

void tst_Tutor::llmOllamaBodyAndChunk()
{
	QList<LlmMessage> msgs = {
		{ QStringLiteral("system"), QStringLiteral("Be concise.") },
		{ QStringLiteral("user"), QStringLiteral("Explain 1. e4") }
	};
	const QByteArray body = LlmClient::buildOllamaRequestBody(QStringLiteral("llama3.1:8b"), msgs, 0.4);
	const QJsonObject obj = QJsonDocument::fromJson(body).object();
	QCOMPARE(obj.value(QStringLiteral("model")).toString(), QStringLiteral("llama3.1:8b"));
	QCOMPARE(obj.value(QStringLiteral("stream")).toBool(), true);
	QCOMPARE(obj.value(QStringLiteral("messages")).toArray().size(), 2);

	bool done = false;
	const QString delta = LlmClient::parseOllamaChunkLine(
		QByteArrayLiteral("{\"message\":{\"role\":\"assistant\",\"content\":\"Hello \"},\"done\":false}"), &done);
	QCOMPARE(delta, QStringLiteral("Hello "));
	QVERIFY(!done);

	const QString endDelta = LlmClient::parseOllamaChunkLine(
		QByteArrayLiteral("{\"message\":{\"role\":\"assistant\",\"content\":\"world\"},\"done\":true}"), &done);
	QCOMPARE(endDelta, QStringLiteral("world"));
	QVERIFY(done);

	bool isThinking = false;
	const QString thinkDelta = LlmClient::parseOllamaChunkLine(
		QByteArrayLiteral("{\"message\":{\"role\":\"assistant\",\"thinking\":\"Checking tactics\",\"content\":\"\"},\"done\":false}"),
		&done, &isThinking);
	QVERIFY(thinkDelta.isEmpty());
	QVERIFY(isThinking);

	// Ollama think parameter mapping
	const QJsonObject offObj = QJsonDocument::fromJson(
		LlmClient::buildOllamaRequestBody(QStringLiteral("qwen3"), msgs, 0.4, QStringLiteral("off"))).object();
	QCOMPARE(offObj.value(QStringLiteral("think")).toBool(true), false);

	const QJsonObject lowObj = QJsonDocument::fromJson(
		LlmClient::buildOllamaRequestBody(QStringLiteral("qwen3"), msgs, 0.4, QStringLiteral("low"))).object();
	QCOMPARE(lowObj.value(QStringLiteral("think")).toString(), QStringLiteral("low"));

	const QJsonObject highObj = QJsonDocument::fromJson(
		LlmClient::buildOllamaRequestBody(QStringLiteral("qwen3"), msgs, 0.4, QStringLiteral("high"))).object();
	QCOMPARE(highObj.value(QStringLiteral("think")).toString(), QStringLiteral("high"));

	const QJsonObject defObj = QJsonDocument::fromJson(
		LlmClient::buildOllamaRequestBody(QStringLiteral("qwen3"), msgs, 0.4, QStringLiteral("default"))).object();
	QVERIFY(!defObj.contains(QStringLiteral("think")));
}

void tst_Tutor::llmGeminiBodyAndSse()
{
	QList<LlmMessage> msgs = {
		{ QStringLiteral("system"), QStringLiteral("Coach rules") },
		{ QStringLiteral("user"), QStringLiteral("Why Nf3?") },
		{ QStringLiteral("assistant"), QStringLiteral("Develops a piece.") },
		{ QStringLiteral("user"), QStringLiteral("And d4?") }
	};
	const QByteArray body = LlmClient::buildGeminiRequestBody(msgs, 0.3);
	const QJsonObject obj = QJsonDocument::fromJson(body).object();

	const QJsonArray sysParts = obj.value(QStringLiteral("systemInstruction")).toObject()
		.value(QStringLiteral("parts")).toArray();
	QCOMPARE(sysParts.size(), 1);
	QCOMPARE(sysParts.first().toObject().value(QStringLiteral("text")).toString(), QStringLiteral("Coach rules"));

	const QJsonArray contents = obj.value(QStringLiteral("contents")).toArray();
	QCOMPARE(contents.size(), 3);
	QCOMPARE(contents.at(0).toObject().value(QStringLiteral("role")).toString(), QStringLiteral("user"));
	QCOMPARE(contents.at(1).toObject().value(QStringLiteral("role")).toString(), QStringLiteral("model"));
	QCOMPARE(contents.at(2).toObject().value(QStringLiteral("role")).toString(), QStringLiteral("user"));

	const QString sseDelta = LlmClient::parseGeminiSseData(
		QByteArrayLiteral("{\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"Controls d5.\"}]}}]}"));
	QCOMPARE(sseDelta, QStringLiteral("Controls d5."));

	// Reasoning/thought parts must be skipped from visible commentary.
	bool isThinking = false;
	const QString sseThoughtFiltered = LlmClient::parseGeminiSseData(
		QByteArrayLiteral("{\"candidates\":[{\"content\":{\"parts\":[{\"thought\":true,\"text\":\"internal reasoning\"},{\"text\":\"Visible advice.\"}]}}]}"),
		&isThinking);
	QCOMPARE(sseThoughtFiltered, QStringLiteral("Visible advice."));
	QVERIFY(!isThinking);

	const QString sseThoughtOnly = LlmClient::parseGeminiSseData(
		QByteArrayLiteral("{\"candidates\":[{\"content\":{\"parts\":[{\"thought\":true,\"text\":\"internal reasoning\"}]}}]}"),
		&isThinking);
	QVERIFY(sseThoughtOnly.isEmpty());
	QVERIFY(isThinking);

	// usageMetadata extraction (including thoughtsTokenCount)
	LlmUsageStats usage;
	const QString sseUsage = LlmClient::parseGeminiSseData(
		QByteArrayLiteral("{\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"Done.\"}]}}],"
				  "\"usageMetadata\":{\"promptTokenCount\":210,\"candidatesTokenCount\":145,\"thoughtsTokenCount\":320}}"),
		&isThinking, &usage);
	QCOMPARE(sseUsage, QStringLiteral("Done."));
	QVERIFY(usage.hasThoughtCount);
	QCOMPARE(usage.promptTokens, 210);
	QCOMPARE(usage.outputTokens, 145);
	QCOMPARE(usage.thoughtTokens, 320);

	// Gemini 3/4+ uses thinkingLevel
	const QJsonObject g4Off = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-4-helium"), QStringLiteral("off"))).object();
	QCOMPARE(g4Off.value(QStringLiteral("generationConfig")).toObject()
		.value(QStringLiteral("thinkingConfig")).toObject()
		.value(QStringLiteral("thinkingLevel")).toString(), QStringLiteral("minimal"));

	const QJsonObject g4Med = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-4-helium"), QStringLiteral("medium"))).object();
	QCOMPARE(g4Med.value(QStringLiteral("generationConfig")).toObject()
		.value(QStringLiteral("thinkingConfig")).toObject()
		.value(QStringLiteral("thinkingLevel")).toString(), QStringLiteral("medium"));

	const QJsonObject g4Def = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-4-helium"), QStringLiteral("default"))).object();
	QVERIFY(!g4Def.value(QStringLiteral("generationConfig")).toObject().contains(QStringLiteral("thinkingConfig")));

	// Gemini 2.5 uses thinkingBudget
	const QJsonObject g25FlashOff = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-2.5-flash"), QStringLiteral("off"))).object();
	QCOMPARE(g25FlashOff.value(QStringLiteral("generationConfig")).toObject()
		.value(QStringLiteral("thinkingConfig")).toObject()
		.value(QStringLiteral("thinkingBudget")).toInt(-1), 0);

	const QJsonObject g25FlashLow = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-2.5-flash"), QStringLiteral("low"))).object();
	QCOMPARE(g25FlashLow.value(QStringLiteral("generationConfig")).toObject()
		.value(QStringLiteral("thinkingConfig")).toObject()
		.value(QStringLiteral("thinkingBudget")).toInt(-1), 1024);

	const QJsonObject g25ProOff = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-2.5-pro"), QStringLiteral("off"))).object();
	QCOMPARE(g25ProOff.value(QStringLiteral("generationConfig")).toObject()
		.value(QStringLiteral("thinkingConfig")).toObject()
		.value(QStringLiteral("thinkingBudget")).toInt(-1), 128);

	// Older models omit thinkingConfig
	const QJsonObject g20Off = QJsonDocument::fromJson(
		LlmClient::buildGeminiRequestBody(msgs, 0.3, QStringLiteral("gemini-2.0-flash"), QStringLiteral("off"))).object();
	QVERIFY(!g20Off.value(QStringLiteral("generationConfig")).toObject().contains(QStringLiteral("thinkingConfig")));

	QVERIFY(LlmClient::parseGeminiSseData(QByteArrayLiteral("[DONE]")).isEmpty());

	const QByteArray modelsJson = QByteArrayLiteral(
		"{\"models\":["
		"{\"name\":\"models/gemini-2.5-flash\",\"supportedGenerationMethods\":[\"generateContent\",\"countTokens\"]},"
		"{\"name\":\"models/text-embedding-004\",\"supportedGenerationMethods\":[\"embedContent\"]},"
		"{\"name\":\"models/gemini-2.5-pro\",\"supportedGenerationMethods\":[\"generateContent\"]},"
		"{\"name\":\"models/gemini-2.5-flash\",\"supportedGenerationMethods\":[\"generateContent\"]}"
		"]}");
	const QStringList parsedModels = LlmClient::parseGeminiModelsResponse(modelsJson);
	QCOMPARE(parsedModels, (QStringList() << QStringLiteral("gemini-2.5-flash") << QStringLiteral("gemini-2.5-pro")));
}

void tst_Tutor::llmClaudeBodySseAndModels()
{
	QList<LlmMessage> msgs = {
		{ QStringLiteral("system"), QStringLiteral("Coach rules") },
		{ QStringLiteral("user"), QStringLiteral("Why Nf3?") },
		{ QStringLiteral("assistant"), QStringLiteral("Develops a piece.") },
		{ QStringLiteral("user"), QStringLiteral("And d4?") }
	};

	// Off mode: includes clamped temperature, omits thinking.
	const QJsonObject offObj = QJsonDocument::fromJson(
		LlmClient::buildClaudeRequestBody(QStringLiteral("claude-sonnet-4-5"), msgs, 1.4, QStringLiteral("off"))).object();
	QCOMPARE(offObj.value(QStringLiteral("model")).toString(), QStringLiteral("claude-sonnet-4-5"));
	QCOMPARE(offObj.value(QStringLiteral("system")).toString(), QStringLiteral("Coach rules"));
	QCOMPARE(offObj.value(QStringLiteral("max_tokens")).toInt(), 1024);
	QCOMPARE(offObj.value(QStringLiteral("temperature")).toDouble(), 1.0);
	QVERIFY(!offObj.contains(QStringLiteral("thinking")));
	QCOMPARE(offObj.value(QStringLiteral("messages")).toArray().size(), 3);

	// Low thinking: enables thinking with budget 1024, max_tokens > budget, omits temperature.
	const QJsonObject lowObj = QJsonDocument::fromJson(
		LlmClient::buildClaudeRequestBody(QStringLiteral("claude-sonnet-4-5"), msgs, 0.7, QStringLiteral("low"))).object();
	QCOMPARE(lowObj.value(QStringLiteral("thinking")).toObject().value(QStringLiteral("type")).toString(), QStringLiteral("enabled"));
	QCOMPARE(lowObj.value(QStringLiteral("thinking")).toObject().value(QStringLiteral("budget_tokens")).toInt(), 1024);
	QVERIFY(lowObj.value(QStringLiteral("max_tokens")).toInt() > 1024);
	QVERIFY(!lowObj.contains(QStringLiteral("temperature")));

	// Medium thinking: budget 4096.
	const QJsonObject medObj = QJsonDocument::fromJson(
		LlmClient::buildClaudeRequestBody(QStringLiteral("claude-sonnet-4-5"), msgs, 0.7, QStringLiteral("medium"))).object();
	QCOMPARE(medObj.value(QStringLiteral("thinking")).toObject().value(QStringLiteral("budget_tokens")).toInt(), 4096);

	// SSE parsing: message_start, thinking_delta, text_delta, message_delta.
	bool isThinking = false;
	LlmUsageStats usage;
	QVERIFY(LlmClient::parseClaudeSseData(
		QByteArrayLiteral("{\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":180}}}"),
		&isThinking, &usage).isEmpty());
	QCOMPARE(usage.promptTokens, 180);

	QVERIFY(LlmClient::parseClaudeSseData(
		QByteArrayLiteral("{\"type\":\"content_block_delta\",\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"Checking fork...\"}}"),
		&isThinking, &usage).isEmpty());
	QVERIFY(isThinking);

	const QString text = LlmClient::parseClaudeSseData(
		QByteArrayLiteral("{\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"Strong move.\"}}"),
		&isThinking, &usage);
	QCOMPARE(text, QStringLiteral("Strong move."));
	QVERIFY(!isThinking);

	QVERIFY(LlmClient::parseClaudeSseData(
		QByteArrayLiteral("{\"type\":\"message_delta\",\"usage\":{\"output_tokens\":95}}"),
		&isThinking, &usage).isEmpty());
	QCOMPARE(usage.outputTokens, 95);

	// Models endpoint parsing: deduplicated and sorted.
	const QByteArray modelsJson = QByteArrayLiteral(
		"{\"data\":[{\"id\":\"claude-sonnet-4-5\"},{\"id\":\"claude-haiku-4-5\"},{\"id\":\"claude-sonnet-4-5\"}]}");
	QCOMPARE(LlmClient::parseClaudeModelsResponse(modelsJson),
		 (QStringList() << QStringLiteral("claude-haiku-4-5") << QStringLiteral("claude-sonnet-4-5")));
}

void tst_Tutor::clampAdvisorMoveTime()
{
	// Infinite human clock keeps configured time unchanged (including 0 = no limit).
	QCOMPARE(clampAdvisorMoveTimeMs(10000, 0, true), 10000);
	QCOMPARE(clampAdvisorMoveTimeMs(0, 0, true), 0);

	// 5 min human + 10 s HA -> full 10 s.
	QCOMPARE(clampAdvisorMoveTimeMs(10000, 300000, false), 10000);

	// 15 s human + 10 s HA -> clamped to 50% (7.5 s).
	QCOMPARE(clampAdvisorMoveTimeMs(10000, 15000, false), 7500);

	// 3 s human + 10 s HA -> clamped to remaining - 2 s (1.0 s).
	QCOMPARE(clampAdvisorMoveTimeMs(10000, 3000, false), 1000);

	// <= 2 s human -> skip (-1) so HA never flags the human.
	QCOMPARE(clampAdvisorMoveTimeMs(10000, 2000, false), -1);
	QCOMPARE(clampAdvisorMoveTimeMs(10000, 1500, false), -1);

	// Timed game with "No limit" (0) still clamps below human's clock.
	QCOMPARE(clampAdvisorMoveTimeMs(0, 20000, false), 10000);
	QCOMPARE(clampAdvisorMoveTimeMs(0, 3000, false), 1000);
}

QTEST_MAIN(tst_Tutor)
#include "tst_tutor.moc"
