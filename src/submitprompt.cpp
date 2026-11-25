/*
 * Copyright 2024-2026 NXP
 *
 * NXP Proprietary. This software is owned or controlled by NXP and may only be
 * used strictly in accordance with the applicable license terms.  By expressly
 * accepting such terms or by downloading, installing, activating and/or
 * otherwise using the software, you are agreeing that you have read, and that
 * you agree to comply with and are bound by, such license terms.  If you do
 * not agree to be bound by the applicable license terms, then you may not
 * retain, install, activate or otherwise use the software.
 *
 */

#include "submitprompt.h"

#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSubmitPrompt, "submit.prompt")

namespace {
// Default values - tuned for embedded systems
constexpr const char *DEFAULT_PROMPT =
    "Describe the steps involved in machine learning model training.";
constexpr int DEFAULT_TTFT_MS = 2100;
constexpr int DEFAULT_MODEL_LOAD_TIME_MS = 111000;  // ~1.85 minutes
constexpr int PROGRESS_MIN = 0;
constexpr int PROGRESS_MAX = 100;
}  // namespace

SubmitPrompt::SubmitPrompt(int endpoint, const QString &group, QObject *parent)
    : QObject(parent),
      m_promptText(DEFAULT_PROMPT),
      m_initialEndpoint(endpoint),
      m_initialGroup(group),
      m_currentModelIndex(-1),
      m_modelLoadTime(DEFAULT_MODEL_LOAD_TIME_MS),
      m_modelLoadProgress(0),
      m_TTFT(DEFAULT_TTFT_MS),
      m_processingLLM(false),
      m_progressTTFT(false),
      m_loadModel(false),
      m_modelLoaded(false),
      m_modelsLoading(true),
      m_submitButtonEnabled(true),
      m_isDownloadingModels(false),
      m_downloadProgress(0),
      m_hasDownloadError(false),
      m_downloadProcess(nullptr),
      m_currentDownloadIndex(0),
      m_aafConnector(nullptr) {

  m_modelsToDownload = QStringList()
      << "nxp/Qwen2.5-7B-Instruct-Ara240"
      << "nxp/Qwen2.5-Coder-1.5B-Ara240";

  initializeDefaults();
  initializeEndpoint(endpoint, group);
  connectSignals();

  qCDebug(lcSubmitPrompt) << "SubmitPrompt initialized with endpoint:"
                          << endpoint << "group:" << group;
}

SubmitPrompt::~SubmitPrompt() {
  // Cancel any ongoing requests before destruction
  if (m_aafConnector && m_processingLLM) {
    m_aafConnector->cancelRequest();
  }
  // m_aafConnector is deleted automatically by Qt parent-child relationship
  qCDebug(lcSubmitPrompt) << "SubmitPrompt destroyed";
}

// ============================================================================
// Initialization
// ============================================================================

void SubmitPrompt::initializeDefaults() {
  m_aafConnector = new AAFConnector(this);
  if (!m_aafConnector) {
    qCCritical(lcSubmitPrompt) << "Failed to create AAFConnector";
    return;
  }
}

void SubmitPrompt::initializeEndpoint(int endpoint, const QString &endpointName) {
  // Format and set the initial endpoint display string
  if(m_currentEndpoint == endpointName && m_endpoint == endpoint) {
    return;
  }
  m_currentEndpoint = endpointName;
  m_endpoint = endpoint;
  qCDebug(lcSubmitPrompt) << "Endpoint set to:" << m_currentEndpoint;
}

void SubmitPrompt::connectSignals() {
  if (!m_aafConnector) {
    qCCritical(lcSubmitPrompt)
        << "Cannot connect signals: AAFConnector is null";
    return;
  }

  // Model list signals
  connect(m_aafConnector, &AAFConnector::modelsListReceived, this,
          &SubmitPrompt::onModelsListReceived);
  connect(m_aafConnector, &AAFConnector::modelsListError, this,
          &SubmitPrompt::onModelsListError);

  // Response signals
  connect(m_aafConnector, &AAFConnector::responseReceived, this,
          &SubmitPrompt::onAgentResponseReceived);
  connect(m_aafConnector, &AAFConnector::errorOccurred, this,
          &SubmitPrompt::onAgentError);

  // Request state signals
  connect(m_aafConnector, &AAFConnector::requestStarted, this,
          [this]() { setProcessingLLM(true); });
  connect(m_aafConnector, &AAFConnector::requestFinished, this,
          [this]() { setProcessingLLM(false); });

  // Token streaming
  connect(m_aafConnector, &AAFConnector::tokenReceived, this,
          &SubmitPrompt::appendOutputToken);

  // Metrics
  connect(m_aafConnector, &AAFConnector::metricsReceived, this,
          &SubmitPrompt::setOutputStats);

  // Model loading signals
  connect(m_aafConnector, &AAFConnector::modelLoadStarted, this,
          [this](const QString &modelName) {
            qCDebug(lcSubmitPrompt) << "Model load started:" << modelName;
            setLoadModel(true);
            setModelLoadProgress(PROGRESS_MIN);
          });

  connect(m_aafConnector, &AAFConnector::modelLoadCompleted, this,
          [this](const QString &modelName) {
            qCDebug(lcSubmitPrompt) << "Model load completed:" << modelName;
            setModelLoaded(true);
            setLoadModel(false);
            setModelLoadProgress(PROGRESS_MAX);
          });

  connect(m_aafConnector, &AAFConnector::modelReady, this,
          [this](const QString &modelName) {
            qCDebug(lcSubmitPrompt) << "Model ready:" << modelName;
            setModelLoaded(true);
            setLoadModel(false);
            setModelLoadProgress(PROGRESS_MAX);
          });

  connect(m_aafConnector, &AAFConnector::modelStillLoading, this,
          [this](const QString &modelName, int progress) {
            Q_UNUSED(modelName)
            setModelLoadProgress(progress);
          });

  connect(m_aafConnector, &AAFConnector::modelOperationError, this,
          [this](const QString &error) {
            qCWarning(lcSubmitPrompt) << "Model operation error:" << error;
            setModelLoadProgress(PROGRESS_MIN);
            setLoadModel(false);
            setModelLoaded(false);
          });

  connect(m_aafConnector, &AAFConnector::devicesReceived,
          this, [this](const QStringList &names) {
            qCDebug(lcSubmitPrompt) << "Endpoints populated:" << names;
            m_endpointNames = names;
            emit endpointNamesChanged();
          });

  connect(m_aafConnector, &AAFConnector::inferenceCancelled, this,
          [this]() {
            qCWarning(lcSubmitPrompt) << "Inference request cancelled completed";
            setProcessingLLM(false);
            cleanGUI();
          });

  // Start connection and fetch devices once
  m_aafConnector->connectToServer();
  m_aafConnector->requestDevices();

}

// ============================================================================
// Public Invokable Methods
// ============================================================================

void SubmitPrompt::stopLlm() {
  if (!m_aafConnector) {
    qCWarning(lcSubmitPrompt) << "Cannot stop LLM: AAFConnector is null";
    return;
  }

  if (!m_processingLLM) {
    qCDebug(lcSubmitPrompt) << "No active LLM processing to stop";
    return;
  }

  qCDebug(lcSubmitPrompt) << "LLM processing stopped";
  m_aafConnector->cancelRequest();
  emit triggerStopLlm();
}

void SubmitPrompt::ejectModel() {
  if (!m_aafConnector) {
    qCWarning(lcSubmitPrompt) << "Cannot eject: AAFConnector is null";
    return;
  }

  if (!m_modelLoaded) {
    qCDebug(lcSubmitPrompt) << "No model loaded to eject";
    return;
  }

  if (!validateModelIndex(m_currentModelIndex)) {
    qCWarning(lcSubmitPrompt) << "Cannot eject: invalid model index";
    return;
  }

  const ModelInfo &selectedModel = m_availableModels[m_currentModelIndex];
  qCDebug(lcSubmitPrompt) << "Ejecting model:" << selectedModel.name;

  m_aafConnector->removeModel(selectedModel.name);
  setModelLoaded(false);
  setModelLoadProgress(PROGRESS_MIN);
  cleanGUI();

  loadLlmParamsFromConfig(AAFConfig::CONFIG_PATH);
  qCDebug(lcSubmitPrompt) << "llm_params reset to server_config baseline after eject";
}

QStringList SubmitPrompt::getAvailableModels() const {
  return m_availableModelNames;
}

void SubmitPrompt::refreshModelsList() {
  if (!m_aafConnector) {
    qCWarning(lcSubmitPrompt) << "Cannot refresh: AAFConnector is null";
    return;
  }

  qCDebug(lcSubmitPrompt) << "Refreshing models list from config...";
  m_modelsLoading = true;
  emit modelsLoadingChanged();
  m_aafConnector->loadModelsFromConfig(AAFConfig::CONFIG_PATH);
}

void SubmitPrompt::killConnectorProcess() {
  QProcess::execute("pkill", QStringList() << "connector");
}

void SubmitPrompt::submitPrompt() {
  if (!m_aafConnector) {
    qCWarning(lcSubmitPrompt) << "Cannot submit: AAFConnector is null";
    return;
  }

  if (m_promptText.isEmpty()) {
    qCWarning(lcSubmitPrompt) << "Cannot submit: empty prompt";
    return;
  }

  if (m_processingLLM) {
    qCWarning(lcSubmitPrompt) << "Cannot submit: already processing";
    return;
  }

  if (!m_modelLoaded) {
    qCWarning(lcSubmitPrompt) << "Cannot submit: no model loaded";
    return;
  }

  qCDebug(lcSubmitPrompt) << "Submitting prompt, length:"
                          << m_promptText.length();
  cleanGUI();
  // Push current llm_params into the connector before each request
  m_aafConnector->setLlmParams(m_llmParams);
  m_aafConnector->sendTextPrompt(m_promptText);
}

// ============================================================================
// Getters
// ============================================================================

QString SubmitPrompt::promptText() const { return m_promptText; }
bool SubmitPrompt::processingLLM() const { return m_processingLLM; }
QString SubmitPrompt::outputLlm() const { return m_outputLlm; }
QString SubmitPrompt::outputStats() const { return m_outputStats; }
bool SubmitPrompt::progressTTFT() const { return m_progressTTFT; }
int SubmitPrompt::TTFT() const { return m_TTFT; }
int SubmitPrompt::modelLoadTime() const { return m_modelLoadTime; }
bool SubmitPrompt::loadModel() const { return m_loadModel; }
bool SubmitPrompt::modelLoaded() const { return m_modelLoaded; }
bool SubmitPrompt::submitButtonEnabled() const { return m_submitButtonEnabled; }
int SubmitPrompt::currentModelIndex() const { return m_currentModelIndex; }
bool SubmitPrompt::modelsLoading() const { return m_modelsLoading; }
QString SubmitPrompt::modelsLoadingError() const {
  return m_modelsLoadingError;
}
int SubmitPrompt::modelLoadProgress() const { return m_modelLoadProgress; }
QString SubmitPrompt::currentEndpoint() const { return m_currentEndpoint; }

QString SubmitPrompt::currentModelName() const {
  if (validateModelIndex(m_currentModelIndex)) {
    return m_availableModelNames[m_currentModelIndex];
  }
  return QStringLiteral("Unknown");
}

bool SubmitPrompt::isDownloadingModels() const { return m_isDownloadingModels; }
int SubmitPrompt::downloadProgress() const { return m_downloadProgress; }
QString SubmitPrompt::downloadStatus() const { return m_downloadStatus; }
bool SubmitPrompt::hasDownloadError() const {return m_hasDownloadError; }
bool SubmitPrompt::userCancelledDownload() const { return m_userCancelledDownload; }
QStringList SubmitPrompt::endpointNames() const { return m_endpointNames; }
QVariantMap SubmitPrompt::llmParams() const { return m_llmParams; }
QVariantMap SubmitPrompt::defaultLlmParams() const { return m_defaultLlmParams; }


// ============================================================================
// Setters
// ============================================================================

void SubmitPrompt::setPromptText(const QString &inputPrompt) {
  if (m_promptText == inputPrompt) {
    return;
  }

  m_promptText = inputPrompt;
  emit promptTextChanged();
}

void SubmitPrompt::setProcessingLLM(bool status) {
  if (m_processingLLM == status) {
    return;
  }
  m_processingLLM = status;
  emit processingLLMChanged();

  // Update submit button state based on processing status
  setSubmitButtonEnabled(!status && m_modelLoaded);
}

void SubmitPrompt::setOutputLlm(const QString &newOutputLlm) {
  if (m_outputLlm == newOutputLlm) {
    return;
  }
  m_outputLlm = newOutputLlm;
  emit outputLlmChanged();
}

void SubmitPrompt::setOutputStats(const QString &newOutputStats) {
  if (m_outputStats == newOutputStats) {
    return;
  }
  m_outputStats = newOutputStats;
  emit outputStatsChanged();
}

void SubmitPrompt::setProgressTTFT(bool newProgressTTFT) {
  if (m_progressTTFT == newProgressTTFT) {
    return;
  }
  m_progressTTFT = newProgressTTFT;
  emit progressTTFTChanged();
}

void SubmitPrompt::setTTFT(int newTTFT) {
  if (m_TTFT == newTTFT || newTTFT < 0) {
    return;
  }
  m_TTFT = newTTFT;
  emit TTFTChanged();
}

void SubmitPrompt::setModelLoadTime(int newModelLoadTime) {
  if (m_modelLoadTime == newModelLoadTime || newModelLoadTime < 0) {
    return;
  }
  m_modelLoadTime = newModelLoadTime;
  emit modelLoadTimeChanged();
}

void SubmitPrompt::setLoadModel(bool newLoadModel) {
  if (m_loadModel == newLoadModel) {
    return;
  }

  if (!m_aafConnector) {
    qCWarning(lcSubmitPrompt) << "Cannot load model: AAFConnector is null";
    return;
  }

  m_loadModel = newLoadModel;

  if (m_loadModel && !m_modelLoaded &&
      validateModelIndex(m_currentModelIndex)) {
    cleanGUI();
    const ModelInfo &selectedModel = m_availableModels[m_currentModelIndex];
    qCDebug(lcSubmitPrompt) << "Loading model:" << selectedModel.name << "\n"
                            << "Type:" << selectedModel.type << "\n"
                            << "Endpoint:" << m_currentEndpoint << "\n"
                            << "device:" << m_endpoint << "\n";
    m_aafConnector->setModelById(selectedModel.name, m_endpoint);
  }

  emit loadModelChanged();
}

void SubmitPrompt::setModelLoaded(bool newModelLoaded) {
  if (m_modelLoaded == newModelLoaded) {
    return;
  }
  m_modelLoaded = newModelLoaded;
  emit modelLoadedChanged();

  // Update submit button state based on model loaded status
  setSubmitButtonEnabled(newModelLoaded && !m_processingLLM);
}

void SubmitPrompt::setModelLoadProgress(int progress) {
  const int clampedProgress = qBound(PROGRESS_MIN, progress, PROGRESS_MAX);
  if (m_modelLoadProgress == clampedProgress) {
    return;
  }
  m_modelLoadProgress = clampedProgress;
  qCDebug(lcSubmitPrompt) << "Model load progress:" << m_modelLoadProgress
                          << "%";
  emit modelLoadProgressChanged();
}

void SubmitPrompt::setSubmitButtonEnabled(bool enabled) {
  if (m_submitButtonEnabled == enabled) {
    return;
  }
  m_submitButtonEnabled = enabled;
  emit submitButtonEnabledChanged();
}

void SubmitPrompt::setCurrentModelIndex(int index) {
  if (m_currentModelIndex == index) {
    return;
  }

  if (!validateModelIndex(index)) {
    qCWarning(lcSubmitPrompt)
        << "Invalid model index:" << index << "Valid range: 0 -"
        << m_availableModels.size() - 1;
    return;
  }

  if (m_processingLLM) {
    qCWarning(lcSubmitPrompt) << "Cannot change model while processing";
    return;
  }

  m_currentModelIndex = index;
  cleanGUI();

  emit currentModelIndexChanged();
  emit currentModelNameChanged();

  qCDebug(lcSubmitPrompt) << "Model index changed to:" << index << "("
                          << currentModelName() << ")";

  // Load llm_params from config once
  loadLlmParamsFromConfig(AAFConfig::CONFIG_PATH);

  // Load per-model generation params; falls back silently if file not found
  loadLlmParamsFromModelConfig(m_availableModels[index].name);
}

void SubmitPrompt::setCurrentEndpoint(const QString &endpoint) {
  if (m_currentEndpoint == endpoint) {
    return;
  }
  qCDebug(lcSubmitPrompt) << "Endpoint changed from" << m_currentEndpoint
                          << "to" << endpoint;
  m_currentEndpoint = endpoint;
  emit currentEndpointChanged();
}

// ============================================================================
// Response Handlers
// ============================================================================

void SubmitPrompt::appendOutputToken(const QString &token) {
  if (token.isEmpty()) {
    return;
  }
  m_outputLlm.append(token);
  emit outputLlmChanged();
}

void SubmitPrompt::onAgentResponseReceived(const QString &response) {
  qCDebug(lcSubmitPrompt) << "Received complete response, length:"
                          << response.length();
  setOutputLlm(response);
  setProcessingLLM(false);
}

void SubmitPrompt::onAgentError(const QString &error) {
  qCWarning(lcSubmitPrompt) << "AAFConnector error:" << error;
  setOutputLlm(QStringLiteral("Error: %1").arg(error));
  setProcessingLLM(false);
}

void SubmitPrompt::onModelsListReceived(const QList<ModelInfo> &models) {
  if (models.isEmpty()) {
    qCWarning(lcSubmitPrompt) << "Received empty models list";
    onModelsListError(QStringLiteral("No models available"));
    return;
  }
  qCDebug(lcSubmitPrompt) << "Received" << models.size() << "models";

  m_availableModels = models;
  m_availableModelNames.clear();
  m_availableModelNames.reserve(models.size());

  for (const ModelInfo &model : models) {
    const QString displayName = formatModelName(model.name);
    m_availableModelNames.append(displayName);

    qCDebug(lcSubmitPrompt)
        << "Model:" << model.name << "Display:" << displayName
        << "Type:" << model.type << "Enabled:" << model.enabled;
  }

  m_modelsLoading = false;
  m_modelsLoadingError.clear();

  // Set default model if not already set
  if (m_currentModelIndex < 0) {
    setCurrentModelIndex(0);
  }

  emit modelsLoadingChanged();
  emit modelsLoadingErrorChanged();
  emit availableModelsChanged();

}

void SubmitPrompt::onModelsListError(const QString &error) {
  qCWarning(lcSubmitPrompt) << "Failed to load models:" << error;

  m_modelsLoading = false;
  m_modelsLoadingError = error;

  emit modelsLoadingChanged();
  emit modelsLoadingErrorChanged();

  // Try to fetch a default model
  if (m_availableModels.isEmpty() && !m_hasDownloadError) {
    qCDebug(lcSubmitPrompt) << "No models available - user can download manually";
    m_availableModelNames.clear();
    m_availableModels.clear();
    emit availableModelsChanged();
  }
}

// ============================================================================
// Utility Methods
// ============================================================================

void SubmitPrompt::cleanGUI() {
  if (!m_outputLlm.isEmpty()) {
    m_outputLlm.clear();
    emit outputLlmChanged();
  }

  if (!m_outputStats.isEmpty()) {
    m_outputStats.clear();
    emit outputStatsChanged();
  }
}

QString SubmitPrompt::formatModelName(const QString &modelName) const {
  if (modelName.isEmpty()) {
    return QStringLiteral("Unknown Model");
  }

  QString name = modelName;
  name.replace(QLatin1Char('-'), QLatin1Char(' '));
  name.replace(QLatin1Char('_'), QLatin1Char('.'));

  QStringList words = name.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  for (QString &word : words) {
    if (!word.isEmpty() && !word[0].isDigit()) {
      word[0] = word[0].toUpper();
    }
  }

  return words.join(QLatin1Char(' '));
}

QString SubmitPrompt::formatEndpointName(int endpoint,
                                         const QString &group) const {
  // Format endpoint based on group type
  if (group == QLatin1String("all")) {
    return QStringLiteral("All");
  } else if (group == QLatin1String("usb")) {
    return QStringLiteral("USB");
  } else if (group == QLatin1String("pcie")) {
    return QStringLiteral("PCIe%1").arg(endpoint);
  }

  // Default formatting
  return QStringLiteral("PCIe%1").arg(endpoint);
}

QString SubmitPrompt::formatConnectionError() const {
    return QString(
        "# Connection Error\n\n"
        "A secure connection to the server could not be established. "
        "Please try the following steps to fix the issue:\n\n"
        "1. **Check system clock**: Verify your computer's date and time are correct.\n\n"
        "2. **Check network access**: Ensure your internet connection is active and "
        "your firewall or antivirus is not blocking huggingface.co.\n\n"
        "3. **Disable VPN/Proxy**: If you are on a corporate network or using a VPN, "
        "try disconnecting temporarily."
    );
}

bool SubmitPrompt::validateModelIndex(int index) const {
  return index >= 0 && index < m_availableModels.size();
}

// ============================================================================
// Fetch Models Methods
// ============================================================================

void SubmitPrompt::downloadMissingModels() {
  if (m_isDownloadingModels) {
    qCWarning(lcSubmitPrompt) << "Download already in progress";
    return;
  }
  m_userCancelledDownload = false;
  emit userCancelledDownloadChanged();
  qCDebug(lcSubmitPrompt) << "Starting manual model download...";

  // Reset state
  m_currentDownloadIndex = 0;
  setHasDownloadError(false);
  setIsDownloadingModels(true);
  setDownloadProgress(0);

  // Start downloading the first model
  downloadNextModel();
}

void SubmitPrompt::downloadNextModel() {
  // Check if all models are downloaded
  if (m_currentDownloadIndex >= m_modelsToDownload.size()) {
    qCDebug(lcSubmitPrompt) << "All models downloaded successfully";
    setDownloadStatus("All models downloaded successfully!");
    setIsDownloadingModels(false);
    setDownloadProgress(100);

    // Refresh the models list to pick up newly downloaded models
    QTimer::singleShot(500, this, &SubmitPrompt::refreshModelsList);
    emit modelDownloadCompleted();
    return;
  }

  const QString &modelId = m_modelsToDownload[m_currentDownloadIndex];
  qCDebug(lcSubmitPrompt) << "Downloading model"
                          << (m_currentDownloadIndex + 1)
                          << "of" << m_modelsToDownload.size()
                          << ":" << modelId;

  setDownloadStatus(QString("Downloading %1 (%2/%3)...")
                        .arg(modelId)
                        .arg(m_currentDownloadIndex + 1)
                        .arg(m_modelsToDownload.size()));

  // Calculate progress based on model index
  int progressPerModel = 100 / m_modelsToDownload.size();
  int baseProgress = m_currentDownloadIndex * progressPerModel;
  setDownloadProgress(baseProgress);

  // Clean up previous process if exists
  if (m_downloadProcess) {
    m_downloadProcess->disconnect();
    m_downloadProcess->deleteLater();
  }

  // Create new process
  m_downloadProcess = new QProcess(this);

  // Connect signals
  connect(m_downloadProcess, &QProcess::readyReadStandardOutput,
          this, &SubmitPrompt::handleDownloadOutput);
  connect(m_downloadProcess, &QProcess::readyReadStandardError,
          this, &SubmitPrompt::handleDownloadOutput);
  connect(m_downloadProcess, 
          QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
          this, &SubmitPrompt::handleDownloadFinished);
  connect(m_downloadProcess, &QProcess::errorOccurred,
          this, &SubmitPrompt::handleDownloadError);

  // Prepare command: uvx --from /usr/share/python-wheels/fetch_models-1.0.0-py3-none-any.whl fetch_models
  QString program = "/usr/libexec/ara2/scripts/fetch_models.py";
  QStringList arguments;
  arguments << "--repo-id" << modelId;

  qCDebug(lcSubmitPrompt) << "Running command:" << program << arguments.join(" ");
  cleanGUI();

  // Start download process
  m_downloadProcess->start(program, arguments);
  if (!m_downloadProcess->waitForStarted(5000)) {
    qCWarning(lcSubmitPrompt) << "Failed to start download process";
    setDownloadStatus("Failed to start download process");
    setHasDownloadError(true);
    setIsDownloadingModels(false);
  }
}

void SubmitPrompt::handleDownloadFinished(int exitCode, QProcess::ExitStatus exitStatus) {
  const QString &modelId = m_modelsToDownload[m_currentDownloadIndex];

  if (exitStatus == QProcess::NormalExit && exitCode == 0) {
    qCDebug(lcSubmitPrompt) << "Successfully downloaded:" << modelId;

    // Calculate progress
    int progressPerModel = 100 / m_modelsToDownload.size();
    int newProgress = (m_currentDownloadIndex + 1) * progressPerModel;
    setDownloadProgress(newProgress);

    // Move to next model
    m_currentDownloadIndex++;
    downloadNextModel();
  } else {
    qCWarning(lcSubmitPrompt) << "Failed to download model:" << modelId
                              << "Exit code:" << exitCode;

    QString errorOutput = m_downloadProcess->readAllStandardError();
    setDownloadStatus(QString("Failed to download %1: %2")
                          .arg(modelId)
                          .arg(errorOutput.isEmpty() ? "Unknown error" : errorOutput));
    setHasDownloadError(true);

    // Continue with next model (don't stop on error, like postinst)
    m_currentDownloadIndex++;
    downloadNextModel();
  }
}

void SubmitPrompt::handleDownloadError(QProcess::ProcessError error) {
  qCWarning(lcSubmitPrompt) << "Download process error:" << error;

  QString errorMsg;
  switch (error) {
    case QProcess::FailedToStart:
      errorMsg = "Failed to start download. Is 'uvx' installed?";
      break;
    case QProcess::Crashed:
      errorMsg = "Download process crashed";
      break;
    case QProcess::Timedout:
      errorMsg = "Download process timed out";
      break;
    default:
      errorMsg = "Download process error occurred";
      break;
  }

  setDownloadStatus(errorMsg);
  setHasDownloadError(true);
  setIsDownloadingModels(false);
}

void SubmitPrompt::handleDownloadOutput() {
  if (!m_downloadProcess) {
    return;
  }

  QRegularExpression re(R"(\b(\d{1,3})%\|)");
  QString output = m_downloadProcess->readAllStandardOutput();
  QString errorOutput = m_downloadProcess->readAllStandardError();

  if (!output.isEmpty()) {
    qCDebug(lcSubmitPrompt) << "Download output:" << output.trimmed();
    QRegularExpressionMatch match = re.match(output);
    if (match.hasMatch()) {
      int percent = match.captured(1).toInt();
      setDownloadProgress(percent);
    }
  }

  if (!errorOutput.isEmpty()) {
    qCDebug(lcSubmitPrompt) << "Download error output:" << errorOutput.trimmed();
    QRegularExpressionMatch match = re.match(errorOutput);
    if (match.hasMatch()) {
      int percent = match.captured(1).toInt();
      setDownloadProgress(percent);
    } else {
      if (errorOutput.contains("CERTIFICATE_VERIFY_FAILED", Qt::CaseInsensitive)) {
          setOutputLlm(formatConnectionError());
      } else {
          setOutputLlm(errorOutput);
      }
      setHasDownloadError(true);
    }
  }
}

void SubmitPrompt::cancelDownload() {
  if (!m_isDownloadingModels || !m_downloadProcess) {
    return;
  }

  qCDebug(lcSubmitPrompt) << "Cancelling download...";
  m_userCancelledDownload = true;
  emit userCancelledDownloadChanged();

  m_downloadProcess->kill();
  m_downloadProcess->waitForFinished(3000);

  setDownloadStatus("Download cancelled by user");
  setIsDownloadingModels(false);
  setDownloadProgress(0);
}

void SubmitPrompt::setIsDownloadingModels(const bool downloading){
  if (m_isDownloadingModels == downloading) {
    return;
  }
  m_isDownloadingModels = downloading;
  emit isDownloadingModelsChanged();
}

void SubmitPrompt::setDownloadProgress(const int progress){
  if (m_downloadProgress == progress) {
    return;
  }
  m_downloadProgress = progress;
  emit downloadProgressChanged();
}

void SubmitPrompt::setDownloadStatus(const QString &status){
  if (m_downloadStatus == status) {
    return;
  }
  m_downloadStatus = status;
  emit downloadStatusChanged();
}

void SubmitPrompt::setHasDownloadError(const bool &error){
  if (m_hasDownloadError == error) {
    return;
  }
  m_hasDownloadError = error;
  emit hasDownloadErrorChanged();
}

// ============================================================================
// llm_params - runtime configuration
// ============================================================================

void SubmitPrompt::setLlmParams(const QVariantMap &params) {
  if (m_llmParams == params) return;
  m_llmParams = params;
  emit llmParamsChanged();
  qCDebug(lcSubmitPrompt) << "llm_params updated:"
    << "max_completion_tokens=" << m_llmParams.value("max_completion_tokens")
    << "temperature="         << m_llmParams.value("temperature")
    << "top_k="               << m_llmParams.value("top_k")
    << "top_p="               << m_llmParams.value("top_p");
}

void SubmitPrompt::loadLlmParamsFromConfig(const QString &configPath) {
  QFile file(configPath);
  if (!file.open(QIODevice::ReadOnly)) {
    qCWarning(lcSubmitPrompt) << "Cannot open config for llm_params:" << configPath;
    return;
  }
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  file.close();

  const QJsonObject llmJson = doc.object().value("llm_params").toObject();
  if (llmJson.isEmpty()) {
    qCWarning(lcSubmitPrompt) << "llm_params section not found in" << configPath;
    return;
  }

  m_llmParams        = llmJson.toVariantMap();
  m_defaultLlmParams = m_llmParams;
  emit llmParamsChanged();

  qCDebug(lcSubmitPrompt) << "Loaded llm_params from default config:"
    << "max_completion_tokens=" << m_llmParams.value("max_completion_tokens")
    << "temperature="         << m_llmParams.value("temperature")
    << "top_k="               << m_llmParams.value("top_k")
    << "top_p="               << m_llmParams.value("top_p");
}

void SubmitPrompt::loadLlmParamsFromModelConfig(const QString &modelName) {
  // Try /usr/share/llm/{model_name}/generation_config.json
  const QString path = QStringLiteral("%1/%2/generation_config.json")
                           .arg(AAFConfig::MODEL_PATH, modelName);

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    qCDebug(lcSubmitPrompt) << "No generation_config.json for" << modelName
                            << "- keeping server_config.json defaults";
    return;
  } else {
    qCDebug(lcSubmitPrompt) << "Loaded llm_params from " << path << " for model: " << modelName;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  file.close();

  const QJsonObject obj = doc.object();
  if (obj.isEmpty()) {
    qCWarning(lcSubmitPrompt) << "Empty generation_config.json for" << modelName;
    return;
  }

  // Build a merged map: start from the server_config baseline then overlay
  // the four editable fields if present in generation_config.json.
  QVariantMap merged = m_defaultLlmParams;

  auto applyInt = [&](const QString &srcKey, const QString &dstKey) {
    if (obj.contains(srcKey))
      merged[dstKey] = obj.value(srcKey).toInt();
  };
  auto applyDouble = [&](const QString &srcKey, const QString &dstKey) {
    if (obj.contains(srcKey))
      merged[dstKey] = obj.value(srcKey).toDouble();
  };

  // Map generation_config.json field names to internal llm_params keys.
  // "max_length" and "max_new_tokens" both map to max_completion_tokens;
  // prefer max_new_tokens if both are present (more specific).
  applyInt   ("max_length",         "max_completion_tokens");
  applyInt   ("max_new_tokens",     "max_completion_tokens");
  applyDouble("temperature",        "temperature");
  applyInt   ("top_k",              "top_k");
  applyDouble("top_p",              "top_p");
  // Also update non-editable fields when present in the model config
  applyDouble("repetition_penalty", "repeat_penalty");

  m_llmParams        = merged;
  m_defaultLlmParams = merged;
  emit llmParamsChanged();

  qCDebug(lcSubmitPrompt) << "Loaded generation_config.json for" << modelName
    << "max_completion_tokens=" << m_llmParams.value("max_completion_tokens")
    << "temperature="         << m_llmParams.value("temperature")
    << "top_k="               << m_llmParams.value("top_k")
    << "top_p="               << m_llmParams.value("top_p");
  }
