// main.cpp —— 程序入口（对应原版 main 0x17b50）
#include <QApplication>
#include <QTextCodec>
#include "mainwindow.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    // 原版：QTextCodec::setCodecForLocale(codecForName("GBK"))
    QTextCodec* codec = QTextCodec::codecForName("GBK");
    if (codec)
        QTextCodec::setCodecForLocale(codec);

    MainWindow w;
    w.show();
    return app.exec();
}
