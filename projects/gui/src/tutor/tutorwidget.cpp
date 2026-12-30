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

#include "tutor/tutorwidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextBrowser>
#include <QTextDocument>
#include <QVBoxLayout>

TutorWidget::TutorWidget(QWidget* parent)
	: QWidget(parent),
	  m_statusLabel(new QLabel(tr("Idle"), this)),
	  m_analyzeBtn(new QPushButton(tr("Analyze"), this)),
	  m_autoCheck(new QCheckBox(tr("Auto"), this)),
	  m_arrowsCheck(new QCheckBox(tr("Arrows"), this)),
	  m_thinkingCombo(new QComboBox(this)),
	  m_saveCommentBtn(new QPushButton(tr("Save to PGN"), this)),
	  m_candidatesTable(new QTableWidget(0, 5, this)),
	  m_canPlayCandidate(false),
	  m_transcript(new QTextBrowser(this)),
	  m_pendingPlaceholder(tr("Thinking...")),
	  m_chatInput(new QLineEdit(this)),
	  m_sendBtn(new QPushButton(tr("Send"), this)),
	  m_stopBtn(new QPushButton(tr("Stop"), this))
{
	auto* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(4, 4, 4, 4);
	mainLayout->setSpacing(6);

	// Top status & action bar
	auto* controlsRow = new QHBoxLayout();
	controlsRow->setSpacing(6);

	m_statusLabel->setWordWrap(false);
	m_statusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	QFont statusFont = m_statusLabel->font();
	statusFont.setPointSizeF(statusFont.pointSizeF() * 0.92);
	m_statusLabel->setFont(statusFont);

	m_autoCheck->setChecked(true);
	m_autoCheck->setToolTip(tr("Automatically analyze when it is the HA player's turn"));
	m_arrowsCheck->setChecked(true);
	m_arrowsCheck->setToolTip(tr("Show numbered candidate move arrows on the board"));
	m_thinkingCombo->addItem(tr("Off"), QStringLiteral("off"));
	m_thinkingCombo->addItem(tr("Low"), QStringLiteral("low"));
	m_thinkingCombo->addItem(tr("Medium"), QStringLiteral("medium"));
	m_thinkingCombo->addItem(tr("High"), QStringLiteral("high"));
	m_thinkingCombo->addItem(tr("Default"), QStringLiteral("default"));
	m_thinkingCombo->setToolTip(tr("LLM thinking mode ('Off' is fastest for live play)"));
	m_analyzeBtn->setToolTip(tr("Run engine top-3 analysis and generate coach commentary"));
	m_saveCommentBtn->setToolTip(tr("Save the latest coach commentary to the last move's PGN comment"));
	m_saveCommentBtn->setEnabled(false);

	auto* thinkLabel = new QLabel(tr("Think:"), this);
	controlsRow->addWidget(m_statusLabel);
	controlsRow->addWidget(m_autoCheck);
	controlsRow->addWidget(m_arrowsCheck);
	controlsRow->addWidget(thinkLabel);
	controlsRow->addWidget(m_thinkingCombo);
	controlsRow->addWidget(m_analyzeBtn);
	controlsRow->addWidget(m_saveCommentBtn);
	mainLayout->addLayout(controlsRow);

	// Top-3 candidates table
	m_candidatesTable->setHorizontalHeaderLabels(
		QStringList() << tr("#") << tr("Move") << tr("Eval") << tr("Line") << tr("Play"));
	m_candidatesTable->verticalHeader()->hide();
	m_candidatesTable->verticalHeader()->setDefaultSectionSize(28);
	m_candidatesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_candidatesTable->setSelectionMode(QAbstractItemView::SingleSelection);
	m_candidatesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_candidatesTable->setAlternatingRowColors(true);
	m_candidatesTable->setWordWrap(false);
	m_candidatesTable->setColumnWidth(0, 30);
	m_candidatesTable->setColumnWidth(1, 58);
	m_candidatesTable->setColumnWidth(2, 56);
	m_candidatesTable->setColumnWidth(4, 56);
	m_candidatesTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
	m_candidatesTable->setMinimumHeight(112);
	m_candidatesTable->setMaximumHeight(160);
	m_candidatesTable->setToolTip(tr("Click a row to highlight its arrow; double-click or press Play to make the move."));
	mainLayout->addWidget(m_candidatesTable);

	// Commentary & chat transcript
	m_transcript->setOpenExternalLinks(false);
	m_transcript->setReadOnly(true);
	m_transcript->setMinimumHeight(140);
	mainLayout->addWidget(m_transcript, 1);

	// Chat input row
	auto* chatRow = new QHBoxLayout();
	chatRow->setSpacing(4);
	m_chatInput->setPlaceholderText(tr("Ask the coach (e.g. \"Why not Nf6?\")..."));
	m_sendBtn->setDefault(false);
	m_stopBtn->setEnabled(false);
	chatRow->addWidget(m_chatInput, 1);
	chatRow->addWidget(m_sendBtn);
	chatRow->addWidget(m_stopBtn);
	mainLayout->addLayout(chatRow);

	// Signals
	connect(m_analyzeBtn, &QPushButton::clicked, this, &TutorWidget::analyzeRequested);
	connect(m_stopBtn, &QPushButton::clicked, this, &TutorWidget::stopRequested);
	connect(m_autoCheck, &QCheckBox::toggled, this, &TutorWidget::autoAnalyzeToggled);
	connect(m_arrowsCheck, &QCheckBox::toggled, this, &TutorWidget::showArrowsToggled);
	connect(m_thinkingCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
		emit thinkingModeChanged(thinkingMode());
	});
	connect(m_saveCommentBtn, &QPushButton::clicked, this, &TutorWidget::saveCommentRequested);
	connect(m_sendBtn, &QPushButton::clicked, this, &TutorWidget::onSendClicked);
	connect(m_chatInput, &QLineEdit::returnPressed, this, &TutorWidget::onSendClicked);
	connect(m_candidatesTable, &QTableWidget::cellClicked, this, &TutorWidget::onTableCellClicked);
	connect(m_candidatesTable, &QTableWidget::cellDoubleClicked, this, &TutorWidget::onTableCellDoubleClicked);
}

QString TutorWidget::candidateColorHex(int rank)
{
	switch (rank)
	{
	case 1: return QStringLiteral("#2e7d32");
	case 2: return QStringLiteral("#1565c0");
	case 3: return QStringLiteral("#ef6c00");
	default: return QStringLiteral("#616161");
	}
}

bool TutorWidget::autoAnalyzeEnabled() const
{
	return m_autoCheck->isChecked();
}

bool TutorWidget::showArrowsEnabled() const
{
	return m_arrowsCheck->isChecked();
}

void TutorWidget::setAutoAnalyzeEnabled(bool enabled)
{
	m_autoCheck->setChecked(enabled);
}

void TutorWidget::setShowArrowsEnabled(bool enabled)
{
	m_arrowsCheck->setChecked(enabled);
}

QString TutorWidget::thinkingMode() const
{
	return m_thinkingCombo->currentData().toString();
}

void TutorWidget::setThinkingMode(const QString& mode)
{
	const int idx = m_thinkingCombo->findData(mode);
	const bool prev = m_thinkingCombo->blockSignals(true);
	m_thinkingCombo->setCurrentIndex(idx >= 0 ? idx : 0);
	m_thinkingCombo->blockSignals(prev);
}

void TutorWidget::setPendingPlaceholder(const QString& text)
{
	m_pendingPlaceholder = text.isEmpty() ? tr("Thinking...") : text;
	if (!m_entries.isEmpty()
	&&  m_entries.last().kind == QLatin1String("assistant")
	&&  m_entries.last().content.isEmpty())
		rebuildTranscript();
}

void TutorWidget::setStatus(const QString& text, bool isError)
{
	m_statusLabel->setText(text);
	if (isError)
		m_statusLabel->setStyleSheet(QStringLiteral("color: #c62828; font-weight: bold;"));
	else
		m_statusLabel->setStyleSheet(QString());
}

void TutorWidget::clearCandidates()
{
	m_candidates.clear();
	m_playButtons.clear();
	m_candidatesTable->setRowCount(0);
}

void TutorWidget::setCandidates(const QList<TutorCandidate>& candidates)
{
	m_candidates = candidates;
	m_playButtons.clear();
	m_candidatesTable->setRowCount(candidates.size());

	for (int row = 0; row < candidates.size(); ++row)
	{
		const TutorCandidate& c = candidates.at(row);

		auto* rankItem = new QTableWidgetItem(QString::number(c.rank));
		rankItem->setTextAlignment(Qt::AlignCenter);
		rankItem->setBackground(QColor(candidateColorHex(c.rank)));
		rankItem->setForeground(Qt::white);
		QFont rankFont = rankItem->font();
		rankFont.setBold(true);
		rankItem->setFont(rankFont);
		m_candidatesTable->setItem(row, 0, rankItem);

		auto* moveItem = new QTableWidgetItem(c.sanMove.isEmpty() ? c.uciMove : c.sanMove);
		QFont moveFont = moveItem->font();
		moveFont.setBold(true);
		moveItem->setFont(moveFont);
		if (!c.resultingOpening.isEmpty())
			moveItem->setToolTip(c.resultingOpening);
		m_candidatesTable->setItem(row, 1, moveItem);

		auto* evalItem = new QTableWidgetItem(c.formattedScore());
		evalItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		evalItem->setToolTip(tr("Evaluation from White's point of view (depth %1)").arg(c.depth));
		m_candidatesTable->setItem(row, 2, evalItem);

		auto* pvItem = new QTableWidgetItem(c.pvSan);
		pvItem->setToolTip(c.resultingOpening.isEmpty()
			? c.pvSan
			: QStringLiteral("%1\n%2").arg(c.pvSan, c.resultingOpening));
		m_candidatesTable->setItem(row, 3, pvItem);

		auto* playBtn = new QPushButton(tr("Play"), m_candidatesTable);
		playBtn->setEnabled(m_canPlayCandidate);
		playBtn->setToolTip(tr("Play %1 on the board").arg(c.sanMove));
		connect(playBtn, &QPushButton::clicked, this, [this, row]() {
			emit playCandidateRequested(row);
		});
		m_playButtons.append(playBtn);
		m_candidatesTable->setCellWidget(row, 4, playBtn);
	}
}

void TutorWidget::setCanPlayCandidate(bool canPlay)
{
	m_canPlayCandidate = canPlay;
	updatePlayButtonsEnabled();
}

void TutorWidget::updatePlayButtonsEnabled()
{
	for (QPushButton* btn : m_playButtons)
		btn->setEnabled(m_canPlayCandidate);
}

void TutorWidget::setStreaming(bool streaming)
{
	m_stopBtn->setEnabled(streaming);
}

void TutorWidget::resetTranscript(const QString& headerTitle, const QString& openingLine)
{
	m_entries.clear();
	m_latestCommentary.clear();
	m_saveCommentBtn->setEnabled(false);

	if (!headerTitle.isEmpty())
		m_entries.append({ QStringLiteral("header"), headerTitle, openingLine });
	rebuildTranscript();
}

void TutorWidget::beginAssistantMessage(const QString& label)
{
	m_entries.append({ QStringLiteral("assistant"), label, QString() });
	rebuildTranscript();
}

void TutorWidget::appendAssistantDelta(const QString& deltaMarkdown)
{
	if (m_entries.isEmpty() || m_entries.last().kind != QLatin1String("assistant"))
		m_entries.append({ QStringLiteral("assistant"), tr("Coach"), QString() });

	m_entries.last().content += deltaMarkdown;
	m_latestCommentary = m_entries.last().content;
	m_saveCommentBtn->setEnabled(!m_latestCommentary.trimmed().isEmpty());
	rebuildTranscript();
}

void TutorWidget::finishAssistantMessage()
{
	if (!m_entries.isEmpty() && m_entries.last().kind == QLatin1String("assistant"))
	{
		m_latestCommentary = m_entries.last().content;
		m_saveCommentBtn->setEnabled(!m_latestCommentary.trimmed().isEmpty());
	}
	rebuildTranscript();
}

void TutorWidget::appendUserMessage(const QString& text)
{
	m_entries.append({ QStringLiteral("user"), tr("You"), text });
	rebuildTranscript();
}

void TutorWidget::appendSystemNotice(const QString& text, bool isError)
{
	m_entries.append({
		isError ? QStringLiteral("error") : QStringLiteral("notice"),
		QString(),
		text
	});
	rebuildTranscript();
}

QString TutorWidget::latestCommentary() const
{
	return m_latestCommentary;
}

void TutorWidget::rebuildTranscript()
{
	QString html;
	html += QStringLiteral("<html><body style='font-family: sans-serif; font-size: 9.5pt;'>");

	for (const auto& entry : m_entries)
	{
		if (entry.kind == QLatin1String("header"))
		{
			html += QStringLiteral("<div style='margin-bottom: 6px; padding-bottom: 4px; border-bottom: 1px solid #88888855;'>");
			html += QStringLiteral("<b>%1</b>").arg(entry.label.toHtmlEscaped());
			if (!entry.content.isEmpty())
				html += QStringLiteral(" &middot; <i>%1</i>").arg(entry.content.toHtmlEscaped());
			html += QStringLiteral("</div>");
		}
		else if (entry.kind == QLatin1String("user"))
		{
			html += QStringLiteral("<div style='margin: 8px 0 4px 0; padding: 5px 8px; background-color: rgba(21,101,192,0.12); border-left: 3px solid #1565c0;'>");
			html += QStringLiteral("<b>%1:</b> %2").arg(
				entry.label.toHtmlEscaped(),
				entry.content.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>")));
			html += QStringLiteral("</div>");
		}
		else if (entry.kind == QLatin1String("assistant"))
		{
			html += QStringLiteral("<div style='margin: 6px 0;'>");
			html += QStringLiteral("<div style='color: #2e7d32; font-weight: bold; margin-bottom: 2px;'>%1:</div>")
				.arg(entry.label.toHtmlEscaped());
			if (entry.content.isEmpty())
			{
				html += QStringLiteral("<div style='color: #666666; font-style: italic;'>%1</div>")
					.arg(m_pendingPlaceholder.toHtmlEscaped());
			}
			else
			{
				QTextDocument mdDoc;
				mdDoc.setMarkdown(entry.content);
				QString bodyHtml = mdDoc.toHtml();
				// Extract inner <body> contents so multiple entries compose cleanly.
				const int bStart = bodyHtml.indexOf(QLatin1String("<body"));
				if (bStart >= 0)
				{
					const int contentStart = bodyHtml.indexOf(QLatin1Char('>'), bStart);
					const int bEnd = bodyHtml.lastIndexOf(QLatin1String("</body>"));
					if (contentStart >= 0 && bEnd > contentStart)
						bodyHtml = bodyHtml.mid(contentStart + 1, bEnd - contentStart - 1);
				}
				html += bodyHtml;
			}
			html += QStringLiteral("</div>");
		}
		else if (entry.kind == QLatin1String("error"))
		{
			html += QStringLiteral("<div style='margin: 6px 0; padding: 4px 8px; color: #c62828; background-color: rgba(198,40,40,0.10); border-left: 3px solid #c62828;'>%1</div>")
				.arg(entry.content.toHtmlEscaped());
		}
		else
		{
			html += QStringLiteral("<div style='margin: 4px 0; color: #666666; font-style: italic;'>%1</div>")
				.arg(entry.content.toHtmlEscaped());
		}
	}

	html += QStringLiteral("</body></html>");
	m_transcript->setHtml(html);
	if (auto* sb = m_transcript->verticalScrollBar())
		sb->setValue(sb->maximum());
}

void TutorWidget::onSendClicked()
{
	const QString question = m_chatInput->text().trimmed();
	if (question.isEmpty())
		return;
	m_chatInput->clear();
	emit chatQuestionSubmitted(question);
}

void TutorWidget::onTableCellClicked(int row, int column)
{
	Q_UNUSED(column);
	if (row >= 0 && row < m_candidates.size())
		emit candidateSelected(m_candidates.at(row).rank);
}

void TutorWidget::onTableCellDoubleClicked(int row, int column)
{
	Q_UNUSED(column);
	if (m_canPlayCandidate && row >= 0 && row < m_candidates.size())
		emit playCandidateRequested(row);
}
