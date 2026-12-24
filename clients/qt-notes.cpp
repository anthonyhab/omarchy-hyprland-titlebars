#ifndef STOCK_APP
#include "omarchy-menu-qt6.h"
#endif
#include <QApplication>
#include <QMainWindow>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <cstdio>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QMainWindow window;
  window.setWindowTitle("Notes");
  window.resize(700, 400);
  auto editor = new QPlainTextEdit("Select File → New Note to clear this page.");
  editor->document()->setDocumentMargin(24);
  window.setCentralWidget(editor);
  auto file = window.menuBar()->addMenu("&File");
  file->addAction("&New Note", QKeySequence::New, editor, [editor] {
    editor->clear();
    std::puts("new note");
    std::fflush(stdout);
  });
  file->addAction("&Close", QKeySequence::Close, &window, &QWidget::close);
  window.menuBar()->addMenu("&Edit")->addAction("&Undo", QKeySequence::Undo, editor, &QPlainTextEdit::undo);
#ifndef STOCK_APP
  Omarchy::attachMenuBar(window.menuBar());
#endif
  window.show();
  return app.exec();
}
