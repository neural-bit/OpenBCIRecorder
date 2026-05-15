#include "OpenBCIRecorder.h"
#include <QtWidgets/QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/OpenBCIRecorder/app.png"));
    OpenBCIRecorder window;
    window.setWindowTitle("OpenBCI Recorder");
    window.show();
    return app.exec();
}
