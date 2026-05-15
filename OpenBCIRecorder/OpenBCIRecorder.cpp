#include "OpenBCIRecorder.h"
#include <QMessageBox>
#include <QLabel>
#include <QDateTime>


#define OPENBCI_GAIN 1000000
#define SR 250.0

OpenBCIRecorder::OpenBCIRecorder(QWidget* parent) : QMainWindow(parent)
{
    _ui.setupUi(this);
    showMaximized();

    QToolBar* toolbar = addToolBar("");

    // List COM ports
    const auto serialPortInfos = QSerialPortInfo::availablePorts();
    _comboPort = new QComboBox;
    for (const QSerialPortInfo& portInfo : serialPortInfos)
    {
        _comboPort->addItem(portInfo.portName());
    }

    _btnConnect = new QAction("CONNECT", this);
    _btnStreaming = new QAction("Start Streaming", this);
    _btnStreaming->setIcon(QIcon(":/OpenBCIRecorder/play.png"));

    QLabel* lblScale = new QLabel(" Scale ");
    QLabel* lbluV = new QLabel(" uV ");
    _comboScale = new QComboBox;
    _comboScale->addItem("10");
    _comboScale->addItem("20");
    _comboScale->addItem("50");
    _comboScale->addItem("70");
    _comboScale->addItem("100");
    _comboScale->addItem("200");
    _comboScale->addItem("500");
    _comboScale->addItem("1000");
    _comboScale->setCurrentIndex(2);
    _scale = 50;
    connect(_comboScale, &QComboBox::currentTextChanged, this, &OpenBCIRecorder::onComboScale);

    QLabel* lblBandpass = new QLabel(" Bandpass ");
    QLabel* lblHz = new QLabel(" Hz ");
    _comboFreq1 = new QComboBox;
    _comboFreq1->addItem("0.5");
    _comboFreq1->addItem("1");
    _comboFreq1->addItem("2");
    _comboFreq1->addItem("5");
    _comboFreq1->addItem("10");
    _comboFreq1->addItem("20");
    _comboFreq1->addItem("50");

    _comboFreq1->setCurrentIndex(0);
    _freq1 = 0.5;
    connect(_comboFreq1, &QComboBox::currentTextChanged, this, &OpenBCIRecorder::onComboFreq1);

    _comboFreq2 = new QComboBox;
    _comboFreq2->addItem("10");
    _comboFreq2->addItem("20");
    _comboFreq2->addItem("50");
    _comboFreq2->addItem("60");
    _comboFreq2->addItem("70");
    _comboFreq2->addItem("80");
    _comboFreq2->addItem("100");
    _comboFreq2->addItem("150");
    _comboFreq2->addItem("200");
    _comboFreq2->addItem("250");
    _comboFreq2->setCurrentIndex(4);
    _freq2 = 70;
    connect(_comboFreq2, &QComboBox::currentTextChanged, this, &OpenBCIRecorder::onComboFreq2);

    _btnRecording = new QAction("Start Recording", this);
    _btnRecording->setIcon(QIcon(":/OpenBCIRecorder/record.png"));

    toolbar->addAction(_btnConnect);
    toolbar->addWidget(_comboPort);
    toolbar->addSeparator();
    toolbar->addSeparator();
    toolbar->addAction(_btnStreaming);
    toolbar->addSeparator();
    toolbar->addSeparator();
    toolbar->addWidget(lblScale);
    toolbar->addWidget(_comboScale);
    toolbar->addWidget(lbluV);
    toolbar->addSeparator();
    toolbar->addSeparator();
    toolbar->addWidget(lblBandpass);
    toolbar->addWidget(_comboFreq1);
    toolbar->addWidget(_comboFreq2);
    toolbar->addWidget(lblHz);
    toolbar->addSeparator();
    toolbar->addSeparator();
    toolbar->addAction(_btnRecording);


    connect(_btnStreaming, &QAction::triggered, this, &OpenBCIRecorder::onStreaming);
    connect(_btnRecording, &QAction::triggered, this, &OpenBCIRecorder::onRecording);
    connect(_btnConnect, &QAction::triggered, this, &OpenBCIRecorder::onConnect);

    _scope = new ScopeWidget(this);
    setCentralWidget(_scope);

    // UI refresh timer – drains the ring buffer on the UI thread at ~60 Hz
    _displayTimer = new QTimer(this);
    _displayTimer->setInterval(16);   // ~60 fps
    connect(_displayTimer, &QTimer::timeout, this, &OpenBCIRecorder::onDisplayTimer);

    // Filter
    for (int ch = 0; ch < OpenBCIReader::NUM_CHANNELS; ++ch)
    {
        _filter[ch] = new Filtering(SR);
        _filter[ch]->setBandPassFrequencyCorners(_freq1, _freq2);
    }

}

OpenBCIRecorder::~OpenBCIRecorder()
{
    if(_readerRunning)
    {
        _reader->stopStreaming();
        _displayTimer->stop();

        if (_readerThread.joinable())
            _readerThread.join();
    }

    if (_matFile)
    {
        if (!_rawBuffer[0].empty())
            writeToMat();
        Mat_Close(_matFile);
    }

}

void OpenBCIRecorder::onConnect()
{
    if (_isConnected)
    {
        if (_readerRunning)
        {
            QMessageBox::critical(this, "Error", "Stop streaming");
            return;
        }
        _isConnected = false;
        _btnConnect->setText("CONNECT");
        _reader->~OpenBCIReader();
        _reader = nullptr;
    }
    else
    {
        QString selectedPort = _comboPort->currentText();

        if (selectedPort.isEmpty())
        {
            QMessageBox::information(this, "Selection", "No COM ports detected.");
        }
        else
        {
            try
            {
                _reader = new OpenBCIReader(selectedPort.toStdString());
            }
            catch (const std::exception& e)
            {
                QMessageBox::critical(this, "Connection Error", e.what());
            }
        }

        _isConnected = true;
        _btnConnect->setText("DISCONNECT");
    }
}

void OpenBCIRecorder::onStreaming()
{
    if (!_isConnected) return;

    if (_readerRunning)
    {
        if (!_readerRunning.load()) return;

        _readerRunning = false;
        _reader->stopStreaming();
        _displayTimer->stop();

        if (_readerThread.joinable())
            _readerThread.join();

        _btnStreaming->setIcon(QIcon(":/OpenBCIRecorder/play.png"));
    }
    else
    {
        if (_readerRunning.load()) return;

        _writeIdx.store(0, std::memory_order_relaxed);
        _readIdx = 0;

        _readerRunning = true;
        _reader->startStreaming();
        _displayTimer->start();
        _readerThread = std::thread(&OpenBCIRecorder::streamingThread, this);

        _btnStreaming->setIcon(QIcon(":/OpenBCIRecorder/pause.png"));
    }
}

void OpenBCIRecorder::onRecording()
{
    if (!_readerRunning) return;

    if (_isRecording)
    {
        _isRecording = false;
        if (!_rawBuffer[0].empty())
            writeToMat();

        Mat_Close(_matFile);
        _matFile = nullptr;
        _sampleIndex = 0;
        _btnRecording->setIcon(QIcon(":/OpenBCIRecorder/record.png"));
    }
    else
    {
        QDateTime now = QDateTime::currentDateTime();
        QString format = "yyyyMMdd_hhmmss";
        QString fileName = "EEG_" + now.toString(format) + ".mat";
        _matFilePath = fileName.toStdString();

        _matFile = Mat_CreateVer(_matFilePath.c_str(), nullptr, MAT_FT_MAT73);
        if (!_matFile)
        {
            QMessageBox::critical(this, "Error", "Cannot create a MATLAB file");
            return;
        }

        _isRecording = true;
        _btnRecording->setIcon(QIcon(":/OpenBCIRecorder/stop.png"));
    }
}


void OpenBCIRecorder::streamingThread()
{
    double data[OpenBCIReader::NUM_CHANNELS]{};

    while (_readerRunning.load())
    {
        if (_reader->readData(data))
            processData(data);
    }
}

void OpenBCIRecorder::processData(double* data)
{
    // Accumulate raw samples for saving    
    if (_isRecording)
    {
        for (int ch = 0; ch < OpenBCIReader::NUM_CHANNELS; ++ch)
            _rawBuffer[ch].push_back(data[ch] * OPENBCI_GAIN);

        // Write to file
        if (_rawBuffer[0].size() >= BLOCK_SIZE)
            writeToMat();
    }

    // Pack channels into interleaved pairs as processBP expects
    for (int ch = 0; ch < OpenBCIReader::NUM_CHANNELS; ++ch)
    {
        double in[2] = { data[ch] * OPENBCI_GAIN, data[ch] * OPENBCI_GAIN };
        double out[2] = { 0, 0 };
        _filter[ch]->processBP(in, out, 2);
        data[ch] = out[0];
    }

    // Write to ring buffer
    int idx = _writeIdx.load(std::memory_order_relaxed);
    for (int ch = 0; ch < OpenBCIReader::NUM_CHANNELS; ++ch)
        _ring[idx].ch[ch] = data[ch];
    _writeIdx.store((idx + 1) & (RING_SIZE - 1), std::memory_order_release);
}

void OpenBCIRecorder::onDisplayTimer()
{
    const int writeIdx = _writeIdx.load(std::memory_order_acquire);

    while (_readIdx != writeIdx)
    {
        Sample& s = _ring[_readIdx];
        _scope->addSample(s.ch.data(), OpenBCIReader::NUM_CHANNELS);
        _readIdx = (_readIdx + 1) & (RING_SIZE - 1);
    }
}

void OpenBCIRecorder::onComboFreq1(const QString& value)
{
    _freq1 = value.toDouble();

    for (int ch = 0; ch < OpenBCIReader::NUM_CHANNELS; ++ch)
    {
        if (_filter[ch] != nullptr)
        {
            _filter[ch]->setBandPassFrequencyCorners(_freq1, _freq2);
        }
    }
}

void OpenBCIRecorder::onComboFreq2(const QString& value)
{
    _freq2 = value.toDouble();

    for (int ch = 0; ch < OpenBCIReader::NUM_CHANNELS; ++ch)
    {
        if (_filter[ch] != nullptr)
        {
            _filter[ch]->setBandPassFrequencyCorners(_freq1, _freq2);
        }
    }
}

void OpenBCIRecorder::onComboScale(const QString& value)
{
    _scale = value.toInt();
    _scope->setUvPerDiv(_scale);
}

void OpenBCIRecorder::writeToMat()
{
    const int nCh = OpenBCIReader::NUM_CHANNELS;
    const int nSamples = static_cast<int>(_rawBuffer[0].size());
    const int nRows = nCh + 1;  // +1 for sample number channel

    // Column-major layout: [nRows x nSamples]
    // Row 0: sample numbers, Rows 1..nCh: EEG channels
    std::vector<double> flat(nRows * nSamples);
    for (int s = 0; s < nSamples; ++s)
    {
        flat[0 + s * nRows] = static_cast<double>(_sampleIndex + s) / SR;  // sample number
        for (int ch = 0; ch < nCh; ++ch)
            flat[(ch + 1) + s * nRows] = _rawBuffer[ch][s];
    }

    size_t dims[2] = { static_cast<size_t>(nRows), static_cast<size_t>(nSamples) };
    matvar_t* var_data = Mat_VarCreate("y", MAT_C_DOUBLE, MAT_T_DOUBLE, 2, dims, (void*)flat.data(), 0);
    Mat_VarWriteAppend(_matFile, var_data, MAT_COMPRESSION_NONE, 2);
    Mat_VarFree(var_data);

    _sampleIndex += nSamples;

    for (int ch = 0; ch < nCh; ++ch)
        _rawBuffer[ch].clear();
}

