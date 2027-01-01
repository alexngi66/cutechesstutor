/*
    This file is part of Cute Chess.
    Copyright (C) 2008-2018 Cute Chess authors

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

#include "settingsdlg.h"
#include "ui_settingsdlg.h"
#include <QShowEvent>
#include <QSettings>
#include <QFileDialog>
#include <gamemanager.h>
#include <enginemanager.h>
#include "cutechessapp.h"
#include "tutor/llmclient.h"
#include "tutor/tutorpromptbuilder.h"
#include "tutor/tutortypes.h"

SettingsDialog::SettingsDialog(QWidget* parent)
	: QDialog(parent),
	  m_llmClient(new LlmClient(this)),
	  m_loadingTutorSettings(false),
	  ui(new Ui::SettingsDialog)
{
	ui->setupUi(this);
	ui->m_gameSettings->enableSplitTimeControls(true);

	ui->m_tutorProviderCombo->addItem(tr("Ollama (Local / LAN)"), QStringLiteral("ollama"));
	ui->m_tutorProviderCombo->addItem(tr("Google Gemini API"), QStringLiteral("gemini"));
	ui->m_tutorProviderCombo->addItem(tr("Anthropic Claude API"), QStringLiteral("claude"));
	ui->m_geminiModelCombo->addItems(QStringList()
		<< QStringLiteral("gemini-2.5-flash")
		<< QStringLiteral("gemini-2.5-pro")
		<< QStringLiteral("gemini-2.0-flash"));
	ui->m_claudeModelCombo->addItems(QStringList()
		<< QStringLiteral("claude-haiku-4-5")
		<< QStringLiteral("claude-sonnet-4-5")
		<< QStringLiteral("claude-opus-4-5"));
	ui->m_tutorSkillCombo->addItems(QStringList()
		<< QStringLiteral("Beginner")
		<< QStringLiteral("Intermediate")
		<< QStringLiteral("Advanced"));
	ui->m_tutorThinkingCombo->addItem(tr("Off (Fastest)"), QStringLiteral("off"));
	ui->m_tutorThinkingCombo->addItem(tr("Low"), QStringLiteral("low"));
	ui->m_tutorThinkingCombo->addItem(tr("Medium"), QStringLiteral("medium"));
	ui->m_tutorThinkingCombo->addItem(tr("High"), QStringLiteral("high"));
	ui->m_tutorThinkingCombo->addItem(tr("Model Default"), QStringLiteral("default"));

	refreshAdvisorEngines();
	readSettings();
	updateLlmProviderUi();

	connect(ui->m_highlightLegalMovesCheck, &QCheckBox::toggled,
		this, [=](bool checked)
	{
		QSettings().setValue("ui/highlight_legal_moves", checked);
	});

	connect(ui->m_showMoveArrowsCheck, &QCheckBox::toggled,
		this, [=](bool checked)
	{
		QSettings().setValue("ui/show_move_arrows", checked);
	});

	connect(ui->m_closeUnusedInitialTabCheck, &QCheckBox::toggled,
		this, [=](bool checked)
	{
		QSettings().setValue("ui/close_unused_initial_tab", checked);
	});

	connect(ui->m_useFullUserNameCheck, &QCheckBox::toggled,
		this, [=](bool checked)
	{
		QSettings().setValue("ui/use_full_user_name", checked);
	});

	connect(ui->m_playersSidesOnClocksCheck, &QCheckBox::toggled,
		this, [=](bool checked)
	{
		QSettings().setValue("ui/display_players_sides_on_clocks", checked);
	});

	connect(ui->m_autoFlipBoardForHumanGamesCheck, &QCheckBox::toggled,
		[=](bool checked)
	{
		QSettings().setValue("ui/auto_flip_board_for_human_games", checked);
	});

	connect(ui->m_humanCanPlayAfterTimeoutCheck, &QCheckBox::toggled,
		[=](bool checked)
	{
		QSettings().setValue("games/human_can_play_after_timeout",
				      checked);
	});

	connect(ui->m_moveAnimationSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
		this, [=](int value)
	{
		QSettings().setValue("ui/move_animation_duration", value);
	});

	connect(ui->m_concurrencySpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
		this, [=](int value)
	{
		QSettings().setValue("tournament/concurrency", value);
		CuteChessApplication::instance()->gameManager()->setConcurrency(value);
	});

	connect(ui->m_siteEdit, &QLineEdit::textChanged,
		[=](const QString& site)
	{
		QSettings().setValue("pgn/site", site);
	});

	connect(ui->m_defaultPgnOutFileEdit, &QLineEdit::textChanged,
		[=](const QString& defaultPgnFile)
	{
		QSettings().setValue("games/default_pgn_output_file", defaultPgnFile);
	});

	connect(ui->m_tbPathEdit, &QLineEdit::textChanged,
		[=](const QString& tbPath)
	{
		QSettings().setValue("ui/tb_path", tbPath);
	});

	connect(ui->m_tournamentDefaultPgnOutFileEdit, &QLineEdit::textChanged,
		[=](const QString& tourFile)
	{
		QSettings().setValue("tournament/default_pgn_output_file", tourFile);
	});

	connect(ui->m_tournamentDefaultEpdOutFileEdit, &QLineEdit::textChanged,
		[=](const QString& tourEpdFile)
	{
		QSettings().setValue("tournament/default_epd_output_file", tourEpdFile);
	});

	connect(ui->m_browseTbPathBtn, &QPushButton::clicked,
		this, &SettingsDialog::browseTbPath);
	connect(ui->m_defaultPgnOutFileBtn, &QPushButton::clicked,
		this, &SettingsDialog::browseDefaultPgnOutFile);
	connect(ui->m_tournamentDefaultPgnOutFileBtn, &QPushButton::clicked,
		this, &SettingsDialog::browseTournamentDefaultPgnOutFile);
	connect(ui->m_tournamentDefaultEpdOutFileBtn, &QPushButton::clicked,
		this, &SettingsDialog::browseTournamentDefaultEpdOutFile);

	connect(ui->m_fetchOllamaModelsBtn, &QPushButton::clicked,
		this, &SettingsDialog::fetchOllamaModels);
	connect(m_llmClient, &LlmClient::ollamaModelsFetched,
		this, &SettingsDialog::onOllamaModelsFetched);
	connect(ui->m_fetchGeminiModelsBtn, &QPushButton::clicked,
		this, &SettingsDialog::fetchGeminiModels);
	connect(m_llmClient, &LlmClient::geminiModelsFetched,
		this, &SettingsDialog::onGeminiModelsFetched);
	connect(ui->m_fetchClaudeModelsBtn, &QPushButton::clicked,
		this, &SettingsDialog::fetchClaudeModels);
	connect(m_llmClient, &LlmClient::claudeModelsFetched,
		this, &SettingsDialog::onClaudeModelsFetched);

	connect(ui->m_tutorProviderCombo, qOverload<int>(&QComboBox::currentIndexChanged),
		this, [this]() {
			updateLlmProviderUi();
			saveTutorSettings();
		});
	connect(ui->m_tutorEngineCombo, qOverload<int>(&QComboBox::currentIndexChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorMultiPvSpin, qOverload<int>(&QSpinBox::valueChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorDepthSpin, qOverload<int>(&QSpinBox::valueChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorMoveTimeSpin, qOverload<int>(&QSpinBox::valueChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorThreadsSpin, qOverload<int>(&QSpinBox::valueChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorTempSpin, qOverload<double>(&QDoubleSpinBox::valueChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorThinkingCombo, qOverload<int>(&QComboBox::currentIndexChanged),
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_ollamaUrlEdit, &QLineEdit::textChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_ollamaModelCombo, &QComboBox::currentTextChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_geminiKeyEdit, &QLineEdit::textChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_geminiModelCombo, &QComboBox::currentTextChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_claudeKeyEdit, &QLineEdit::textChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_claudeModelCombo, &QComboBox::currentTextChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorAutoAnalyzeCheck, &QCheckBox::toggled,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorShowArrowsCheck, &QCheckBox::toggled,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorSkillCombo, &QComboBox::currentTextChanged,
		this, [this](const QString& newLevel) {
			if (!m_loadingTutorSettings)
			{
				const QString currentText = ui->m_tutorPromptEdit->toPlainText().trimmed();
				const QString prevDefault = TutorPromptBuilder::buildSystemPrompt(m_lastTutorSkillLevel).trimmed();
				if (currentText.isEmpty() || currentText == prevDefault)
				{
					const bool prev = m_loadingTutorSettings;
					m_loadingTutorSettings = true;
					ui->m_tutorPromptEdit->setPlainText(TutorPromptBuilder::buildSystemPrompt(newLevel));
					m_loadingTutorSettings = prev;
				}
				m_lastTutorSkillLevel = newLevel;
			}
			saveTutorSettings();
		});
	connect(ui->m_tutorPromptEdit, &QPlainTextEdit::textChanged,
		this, [this]() { saveTutorSettings(); });
	connect(ui->m_tutorRestorePromptBtn, &QPushButton::clicked,
		this, &SettingsDialog::restoreDefaultTutorPrompt);

	if (EngineManager* em = CuteChessApplication::instance()->engineManager())
	{
		connect(em, &EngineManager::enginesReset, this, &SettingsDialog::refreshAdvisorEngines);
		connect(em, &EngineManager::engineAdded, this, &SettingsDialog::refreshAdvisorEngines);
		connect(em, &EngineManager::engineUpdated, this, &SettingsDialog::refreshAdvisorEngines);
		connect(em, &EngineManager::engineAboutToBeRemoved, this, &SettingsDialog::refreshAdvisorEngines);
	}

	ui->m_gameSettings->onHumanCountChanged(0);
	ui->m_gameSettings->enableSettingsUpdates();
	ui->m_tournamentSettings->enableSettingsUpdates();
}

SettingsDialog::~SettingsDialog()
{
	delete ui;
}

void SettingsDialog::closeEvent(QCloseEvent* event)
{
	if (ui->m_engineManagementWidget->hasConfigChanged())
		ui->m_engineManagementWidget->saveConfig();

	QDialog::closeEvent(event);
}

void SettingsDialog::browseTbPath()
{
	auto dlg = new QFileDialog(
		this, tr("Choose Directory"),
		ui->m_tbPathEdit->text());
	dlg->setFileMode(QFileDialog::Directory);
	dlg->setOption(QFileDialog::ShowDirsOnly);
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setAcceptMode(QFileDialog::AcceptOpen);

	connect(dlg, &QFileDialog::fileSelected, [=](const QString& dir)
	{
		ui->m_tbPathEdit->setText(dir);
		QSettings().setValue("ui/tb_path", dir);
	});
	dlg->open();
}

void SettingsDialog::browseDefaultPgnOutFile()
{
	auto dlg = new QFileDialog(
		this, tr("Select PGN output file"),
		QString(),
		tr("Portable Game Notation (*.pgn)"));
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setAcceptMode(QFileDialog::AcceptSave);
	connect(dlg,
		&QFileDialog::fileSelected,
		ui->m_defaultPgnOutFileEdit,
		&QLineEdit::setText);
	dlg->open();
}

void SettingsDialog::browseTournamentDefaultPgnOutFile()
{
	auto dlg = new QFileDialog(
		this, tr("Select PGN output file"),
		QString(),
		tr("Portable Game Notation (*.pgn)"));
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setAcceptMode(QFileDialog::AcceptSave);
	connect(dlg,
		&QFileDialog::fileSelected,
		ui->m_tournamentDefaultPgnOutFileEdit,
		&QLineEdit::setText);
	dlg->open();
}

void SettingsDialog::browseTournamentDefaultEpdOutFile()
{
	auto dlg = new QFileDialog(
		this, tr("Select EPD output file"),
		QString(),
		tr("Extended Position Description (*.epd)"));
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setAcceptMode(QFileDialog::AcceptSave);
	connect(dlg,
		&QFileDialog::fileSelected,
		ui->m_tournamentDefaultEpdOutFileEdit,
		&QLineEdit::setText);
	dlg->open();
}

void SettingsDialog::readSettings()
{
	QSettings s;

	s.beginGroup("ui");
	ui->m_highlightLegalMovesCheck->setChecked(
		s.value("highlight_legal_moves", true).toBool());
	ui->m_showMoveArrowsCheck->setChecked(
		s.value("show_move_arrows", true).toBool());
	ui->m_closeUnusedInitialTabCheck->setChecked(
		s.value("close_unused_initial_tab", true).toBool());
	ui->m_useFullUserNameCheck->setChecked(
		s.value("use_full_user_name", true).toBool());
	ui->m_playersSidesOnClocksCheck->setChecked(
		s.value("display_players_sides_on_clocks", false).toBool());
	ui->m_autoFlipBoardForHumanGamesCheck->setChecked(
		s.value("auto_flip_board_for_human_games", false).toBool());
	ui->m_tbPathEdit->setText(s.value("tb_path").toString());
	ui->m_moveAnimationSpin->setValue(
		s.value("move_animation_duration", 300).toInt());
	s.endGroup();

	s.beginGroup("pgn");
	ui->m_siteEdit->setText(s.value("site").toString());
	s.endGroup();

	s.beginGroup("games");
	ui->m_humanCanPlayAfterTimeoutCheck
		->setChecked(s.value("human_can_play_after_timeout", true).toBool());
	ui->m_defaultPgnOutFileEdit
		->setText(s.value("default_pgn_output_file").toString());
	s.endGroup();

	s.beginGroup("tournament");
	ui->m_tournamentDefaultPgnOutFileEdit
		->setText(s.value("default_pgn_output_file").toString());
	ui->m_tournamentDefaultEpdOutFileEdit
		->setText(s.value("default_epd_output_file").toString());
	ui->m_concurrencySpin->setValue(s.value("concurrency", 1).toInt());
	s.endGroup();

	m_loadingTutorSettings = true;
	const TutorSettings ts = TutorSettings::load();
	int engineIdx = ui->m_tutorEngineCombo->findData(ts.advisorEngineName);
	ui->m_tutorEngineCombo->setCurrentIndex(engineIdx >= 0 ? engineIdx : 0);
	ui->m_tutorMultiPvSpin->setValue(ts.multiPv);
	ui->m_tutorDepthSpin->setValue(ts.searchDepth);
	ui->m_tutorMoveTimeSpin->setValue(ts.moveTimeMs);
	ui->m_tutorThreadsSpin->setValue(ts.advisorThreads);

	int providerIdx = ui->m_tutorProviderCombo->findData(ts.llmProvider);
	ui->m_tutorProviderCombo->setCurrentIndex(providerIdx >= 0 ? providerIdx : 0);
	ui->m_tutorTempSpin->setValue(ts.temperature);
	int thinkIdx = ui->m_tutorThinkingCombo->findData(ts.thinkingMode);
	ui->m_tutorThinkingCombo->setCurrentIndex(thinkIdx >= 0 ? thinkIdx : 0);
	ui->m_ollamaUrlEdit->setText(ts.ollamaUrl);
	ui->m_ollamaModelCombo->setCurrentText(ts.ollamaModel);
	ui->m_geminiKeyEdit->setText(ts.geminiApiKey);
	ui->m_geminiModelCombo->setCurrentText(ts.geminiModel);
	ui->m_claudeKeyEdit->setText(ts.claudeApiKey);
	ui->m_claudeModelCombo->setCurrentText(ts.claudeModel);

	ui->m_tutorAutoAnalyzeCheck->setChecked(ts.autoAnalyze);
	ui->m_tutorShowArrowsCheck->setChecked(ts.showHintArrows);
	int skillIdx = ui->m_tutorSkillCombo->findText(ts.skillLevel);
	ui->m_tutorSkillCombo->setCurrentIndex(skillIdx >= 0 ? skillIdx : 1);
	m_lastTutorSkillLevel = ui->m_tutorSkillCombo->currentText();
	ui->m_tutorPromptEdit->setPlainText(
		ts.customSystemPrompt.trimmed().isEmpty()
			? TutorPromptBuilder::buildSystemPrompt(m_lastTutorSkillLevel)
			: ts.customSystemPrompt);
	m_loadingTutorSettings = false;
}

void SettingsDialog::refreshAdvisorEngines()
{
	const bool prevLoading = m_loadingTutorSettings;
	m_loadingTutorSettings = true;

	const QString current = ui->m_tutorEngineCombo->currentIndex() >= 0
		? ui->m_tutorEngineCombo->currentData().toString()
		: TutorSettings::load().advisorEngineName;

	ui->m_tutorEngineCombo->clear();
	ui->m_tutorEngineCombo->addItem(tr("(Auto / First UCI Engine)"), QString());

	if (EngineManager* em = CuteChessApplication::instance()->engineManager())
	{
		for (int i = 0; i < em->engineCount(); ++i)
		{
			const EngineConfiguration cfg = em->engineAt(i);
			if (cfg.protocol() == QLatin1String("uci"))
				ui->m_tutorEngineCombo->addItem(cfg.name(), cfg.name());
		}
	}

	const int idx = ui->m_tutorEngineCombo->findData(current);
	ui->m_tutorEngineCombo->setCurrentIndex(idx >= 0 ? idx : 0);
	m_loadingTutorSettings = prevLoading;
}

void SettingsDialog::updateLlmProviderUi()
{
	const QString provider = ui->m_tutorProviderCombo->currentData().toString();
	ui->m_ollamaContainer->setVisible(provider == QLatin1String("ollama"));
	ui->m_geminiContainer->setVisible(provider == QLatin1String("gemini"));
	ui->m_claudeContainer->setVisible(provider == QLatin1String("claude"));
}

void SettingsDialog::saveTutorSettings()
{
	if (m_loadingTutorSettings)
		return;

	TutorSettings ts;
	ts.advisorEngineName = ui->m_tutorEngineCombo->currentData().toString();
	ts.multiPv = ui->m_tutorMultiPvSpin->value();
	ts.searchDepth = ui->m_tutorDepthSpin->value();
	ts.moveTimeMs = ui->m_tutorMoveTimeSpin->value();
	ts.advisorThreads = ui->m_tutorThreadsSpin->value();

	ts.llmProvider = ui->m_tutorProviderCombo->currentData().toString();
	ts.temperature = ui->m_tutorTempSpin->value();
	ts.thinkingMode = ui->m_tutorThinkingCombo->currentData().toString();
	ts.ollamaUrl = ui->m_ollamaUrlEdit->text().trimmed();
	ts.ollamaModel = ui->m_ollamaModelCombo->currentText().trimmed();
	ts.geminiApiKey = ui->m_geminiKeyEdit->text().trimmed();
	ts.geminiModel = ui->m_geminiModelCombo->currentText().trimmed();
	ts.claudeApiKey = ui->m_claudeKeyEdit->text().trimmed();
	ts.claudeModel = ui->m_claudeModelCombo->currentText().trimmed();

	ts.autoAnalyze = ui->m_tutorAutoAnalyzeCheck->isChecked();
	ts.showHintArrows = ui->m_tutorShowArrowsCheck->isChecked();
	ts.skillLevel = ui->m_tutorSkillCombo->currentText();
	const QString editedPrompt = ui->m_tutorPromptEdit->toPlainText().trimmed();
	const QString defaultPrompt = TutorPromptBuilder::buildSystemPrompt(ts.skillLevel).trimmed();
	ts.customSystemPrompt = (editedPrompt.isEmpty() || editedPrompt == defaultPrompt)
		? QString()
		: editedPrompt;
	ts.save();
}

void SettingsDialog::restoreDefaultTutorPrompt()
{
	const QString level = ui->m_tutorSkillCombo->currentText();
	m_lastTutorSkillLevel = level;
	ui->m_tutorPromptEdit->setPlainText(TutorPromptBuilder::buildSystemPrompt(level));
	saveTutorSettings();
}

void SettingsDialog::fetchOllamaModels()
{
	ui->m_fetchOllamaModelsBtn->setEnabled(false);
	ui->m_ollamaStatusLabel->setStyleSheet(QString());
	ui->m_ollamaStatusLabel->setText(tr("Connecting to Ollama..."));
	m_llmClient->fetchOllamaModels(ui->m_ollamaUrlEdit->text());
}

void SettingsDialog::onOllamaModelsFetched(const QStringList& models, const QString& errorMessage)
{
	ui->m_fetchOllamaModelsBtn->setEnabled(true);
	if (!errorMessage.isEmpty())
	{
		ui->m_ollamaStatusLabel->setStyleSheet(QStringLiteral("color: #c62828;"));
		ui->m_ollamaStatusLabel->setText(tr("Failed: %1").arg(errorMessage));
		return;
	}

	const QString current = ui->m_ollamaModelCombo->currentText();
	const bool prevLoading = m_loadingTutorSettings;
	m_loadingTutorSettings = true;
	ui->m_ollamaModelCombo->clear();
	ui->m_ollamaModelCombo->addItems(models);
	if (!current.isEmpty())
		ui->m_ollamaModelCombo->setCurrentText(current);
	else if (!models.isEmpty())
		ui->m_ollamaModelCombo->setCurrentIndex(0);
	m_loadingTutorSettings = prevLoading;
	saveTutorSettings();

	ui->m_ollamaStatusLabel->setStyleSheet(QStringLiteral("color: #2e7d32;"));
	ui->m_ollamaStatusLabel->setText(tr("Found %1 model(s).").arg(models.size()));
}

void SettingsDialog::fetchGeminiModels()
{
	ui->m_fetchGeminiModelsBtn->setEnabled(false);
	ui->m_geminiStatusLabel->setStyleSheet(QString());
	ui->m_geminiStatusLabel->setText(tr("Fetching Gemini models..."));
	m_llmClient->fetchGeminiModels(ui->m_geminiKeyEdit->text());
}

void SettingsDialog::onGeminiModelsFetched(const QStringList& models, const QString& errorMessage)
{
	ui->m_fetchGeminiModelsBtn->setEnabled(true);
	if (!errorMessage.isEmpty())
	{
		ui->m_geminiStatusLabel->setStyleSheet(QStringLiteral("color: #c62828;"));
		ui->m_geminiStatusLabel->setText(tr("Failed: %1").arg(errorMessage));
		return;
	}

	const QString current = ui->m_geminiModelCombo->currentText();
	const bool prevLoading = m_loadingTutorSettings;
	m_loadingTutorSettings = true;
	ui->m_geminiModelCombo->clear();
	ui->m_geminiModelCombo->addItems(models);
	if (!current.isEmpty())
		ui->m_geminiModelCombo->setCurrentText(current);
	else if (!models.isEmpty())
		ui->m_geminiModelCombo->setCurrentIndex(0);
	m_loadingTutorSettings = prevLoading;
	saveTutorSettings();

	ui->m_geminiStatusLabel->setStyleSheet(QStringLiteral("color: #2e7d32;"));
	ui->m_geminiStatusLabel->setText(tr("Found %1 model(s).").arg(models.size()));
}

void SettingsDialog::fetchClaudeModels()
{
	ui->m_fetchClaudeModelsBtn->setEnabled(false);
	ui->m_claudeStatusLabel->setStyleSheet(QString());
	ui->m_claudeStatusLabel->setText(tr("Fetching Claude models..."));
	m_llmClient->fetchClaudeModels(ui->m_claudeKeyEdit->text());
}

void SettingsDialog::onClaudeModelsFetched(const QStringList& models, const QString& errorMessage)
{
	ui->m_fetchClaudeModelsBtn->setEnabled(true);
	if (!errorMessage.isEmpty())
	{
		ui->m_claudeStatusLabel->setStyleSheet(QStringLiteral("color: #c62828;"));
		ui->m_claudeStatusLabel->setText(tr("Failed: %1").arg(errorMessage));
		return;
	}

	const QString current = ui->m_claudeModelCombo->currentText();
	const bool prevLoading = m_loadingTutorSettings;
	m_loadingTutorSettings = true;
	ui->m_claudeModelCombo->clear();
	ui->m_claudeModelCombo->addItems(models);
	if (!current.isEmpty())
		ui->m_claudeModelCombo->setCurrentText(current);
	else if (!models.isEmpty())
		ui->m_claudeModelCombo->setCurrentIndex(0);
	m_loadingTutorSettings = prevLoading;
	saveTutorSettings();

	ui->m_claudeStatusLabel->setStyleSheet(QStringLiteral("color: #2e7d32;"));
	ui->m_claudeStatusLabel->setText(tr("Found %1 model(s).").arg(models.size()));
}
