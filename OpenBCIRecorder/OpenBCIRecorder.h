#pragma once

#include <QtWidgets/QMainWindow>
#include <QTimer>
#include <QComboBox>
#include <QSerialPortInfo>
#include "ui_OpenBCIRecorder.h"

#include "OpenBCIReader.h"
#include "ScopeWidget.h"
#include "Filtering.h"

#include <chrono>
#include <thread>
#include <cmath>
#include <iomanip>
#include <string>
#include <atomic>
#include <csignal> 
#include <string>

#include "matio.h"

class OpenBCIRecorder : public QMainWindow
{
    Q_OBJECT

public:
    OpenBCIRecorder(QWidget *parent = nullptr);
    ~OpenBCIRecorder();


private slots:
    void onConnect();
    void onStreaming();
    void onRecording();
    void onDisplayTimer();
    void onComboFreq1(const QString& value);
    void onComboFreq2(const QString& value);
    void onComboScale(const QString& value);

private:
    void streamingThread();
    void processData(double* data);
    void writeToMat();

private:

    // UI
    Ui::OpenBCIRecorderClass _ui;
    QAction* _btnConnect = nullptr;
    QAction* _btnStreaming = nullptr;
    QAction* _btnRecording = nullptr;
    ScopeWidget* _scope = nullptr;
    QTimer* _displayTimer = nullptr;
    QComboBox* _comboPort;
    QComboBox* _comboFreq1;
    QComboBox* _comboFreq2;
    QComboBox* _comboScale;

    // Thread
    std::thread _readerThread;
    std::atomic<bool> _readerRunning{ false };

    //  Ring buffer
    static constexpr int RING_SIZE = 1024;

    struct Sample
    {
        std::array<double, OpenBCIReader::NUM_CHANNELS> ch{};
    };

    std::array<Sample, RING_SIZE> _ring;
    std::atomic<int> _writeIdx{ 0 };  // writer: reader thread
    int _readIdx{ 0 };  // reader: UI thread only

    // Filter
    Filtering* _filter[OpenBCIReader::NUM_CHANNELS];
    double _freq1 = 0.5;
    double _freq2 = 70;

    // IO
    OpenBCIReader* _reader;
    static constexpr int BLOCK_SIZE = 1000;   // samples 

    std::vector<double>  _rawBuffer[OpenBCIReader::NUM_CHANNELS];
    std::string _matFilePath = "";
    int _chunkIndex = 0;
    size_t _sampleIndex = 0;
    mat_t* _matFile = nullptr;

    // Others
    bool _isConnected = false;
    bool _isRecording = false;
    int _scale = 50;
};

