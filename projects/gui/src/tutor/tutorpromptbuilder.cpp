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

#include "tutor/tutorpromptbuilder.h"

#include <econode.h>

namespace {

QString truncatePvPlies(const QString& pvSan, int maxPlies)
{
	if (maxPlies <= 0 || pvSan.isEmpty())
		return pvSan;
	const QStringList plies = pvSan.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	if (plies.size() <= maxPlies)
		return pvSan;
	return plies.mid(0, maxPlies).join(QLatin1Char(' '));
}

QString formatEcoNode(const EcoNode* node)
{
	if (!node || node->opening().isEmpty())
		return QString();

	QString text;
	const QString code = node->ecoCode();
	if (!code.isEmpty())
		text = code + QLatin1Char(' ');
	text += node->opening();
	const QString var = node->variation();
	if (!var.isEmpty())
		text += QStringLiteral(": ") + var;
	return text;
}

// Walks EcoNode::root() directly so exact leaf matches are returned (upstream
// EcoNode::find() returns nullptr when the move list ends on an exact ECO node).
const EcoNode* findDeepestEcoNode(const QVector<PgnGame::MoveData>& moves,
				  const QString& extraSan = QString())
{
	const EcoNode* current = EcoNode::root();
	if (!current)
		return nullptr;

	const EcoNode* valid = nullptr;
	for (const auto& md : moves)
	{
		if (md.moveString.isEmpty())
			return valid;
		const EcoNode* next = current->child(md.moveString);
		if (!next)
			return valid;
		if (!next->opening().isEmpty())
			valid = next;
		current = next;
	}

	if (!extraSan.isEmpty())
	{
		const EcoNode* next = current->child(extraSan);
		if (next && !next->opening().isEmpty())
			valid = next;
	}

	return valid;
}

} // anonymous namespace

QString TutorPromptBuilder::detectOpening(const QVector<PgnGame::MoveData>& history)
{
	if (history.isEmpty())
		return QString();
	return formatEcoNode(findDeepestEcoNode(history));
}

QString TutorPromptBuilder::detectOpeningAfterMove(const QVector<PgnGame::MoveData>& history,
						     const QString& sanMove)
{
	if (sanMove.isEmpty())
		return QString();
	return formatEcoNode(findDeepestEcoNode(history, sanMove));
}

QString TutorPromptBuilder::formatPgnMoves(const QVector<PgnGame::MoveData>& history,
					   int maxPlies)
{
	if (history.isEmpty())
		return QStringLiteral("(starting position)");

	const int total = history.size();
	int startIdx = 0;
	QString out;
	if (maxPlies > 0 && total > maxPlies)
	{
		startIdx = total - maxPlies;
		out = QStringLiteral("... ");
	}

	for (int i = startIdx; i < total; ++i)
	{
		const int ply = i + 1;
		const bool isWhite = (ply % 2 == 1);
		const int moveNum = (ply + 1) / 2;

		if (isWhite)
			out += QStringLiteral("%1. ").arg(moveNum);
		else if (i == startIdx)
			out += QStringLiteral("%1... ").arg(moveNum);

		out += history.at(i).moveString;
		if (i + 1 < total)
			out += QLatin1Char(' ');
	}
	return out;
}

QString TutorPromptBuilder::buildSystemPrompt(const QString& skillLevel,
					      const QString& customPrompt)
{
	if (!customPrompt.trimmed().isEmpty())
		return customPrompt.trimmed();

	QString audience = QStringLiteral("an intermediate club player (roughly 1200-1600 Elo)");
	if (skillLevel.compare(QLatin1String("Beginner"), Qt::CaseInsensitive) == 0)
		audience = QStringLiteral("a beginner learning core opening principles, tactics, and piece safety");
	else if (skillLevel.compare(QLatin1String("Advanced"), Qt::CaseInsensitive) == 0)
		audience = QStringLiteral("an advanced player who appreciates concrete calculation, positional nuances, and theoretical references");

	return QStringLiteral(
		"You are an encouraging, concise chess coach helping a human player in real time "
		"during a Human Augmented (HA) game.\n"
		"Tailor your explanations for %1.\n"
		"Respond in English (keeping chess moves in standard algebraic notation such as Nf3, exd5).\n"
		"The candidate moves and 4-ply lines come from a chess engine (White POV: + favors White, "
		"- favors Black, +M/-M indicates forced mate). Follow the engine's ranking and evaluations, "
		"and keep formatting clean in Markdown for a narrow side panel.\n\n"
		"For each position, keep your response crisp and scannable for live play (~120-180 words total):\n"
		"1. One sentence summarizing the position/opening and key threat or plan.\n"
		"2. For each candidate (#1, #2, #3), write 1-2 concise sentences covering its idea, "
		"trade-off vs. the others, and any notable opening theory or classic motif.\n"
		"3. End with one short tip on what to watch before deciding."
	).arg(audience);
}

QString TutorPromptBuilder::buildInitialUserPrompt(const QString& fen,
						   Chess::Side sideToMove,
						   const QVector<PgnGame::MoveData>& history,
						   const QString& currentOpening,
						   const QList<TutorCandidate>& candidates)
{
	const QString sideStr = (sideToMove == Chess::Side::Black)
		? QStringLiteral("Black")
		: QStringLiteral("White");
	const int moveNumber = (history.size() / 2) + 1;

	QString prompt;
	prompt += QStringLiteral("### Position\n");
	prompt += QStringLiteral("- **Move:** %1 (%2 to move)\n").arg(moveNumber).arg(sideStr);
	prompt += QStringLiteral("- **FEN:** `%1`\n").arg(fen);
	prompt += QStringLiteral("- **Moves so far:** %1\n").arg(formatPgnMoves(history));
	if (!currentOpening.isEmpty())
		prompt += QStringLiteral("- **Opening (ECO):** %1\n").arg(currentOpening);

	prompt += QStringLiteral("\n### Engine Top Candidates (White POV)\n");
	for (const auto& c : candidates)
	{
		prompt += QStringLiteral("%1. **%2** (eval: `%3`, depth %4)").arg(
			QString::number(c.rank),
			c.sanMove.isEmpty() ? c.uciMove : c.sanMove,
			c.formattedScore(),
			QString::number(c.depth));
		if (!c.resultingOpening.isEmpty())
			prompt += QStringLiteral(" — *%1*").arg(c.resultingOpening);
		if (!c.pvSan.isEmpty())
			prompt += QStringLiteral("\n   - Line: `%1`").arg(truncatePvPlies(c.pvSan, 4));
		prompt += QLatin1Char('\n');
	}

	prompt += QStringLiteral(
		"\n### Request\n"
		"Please analyze this position and explain the candidate moves above."
	);

	return prompt;
}
