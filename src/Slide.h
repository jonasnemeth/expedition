// Bars and the sidebar slide in and out instead of jumping.
#pragma once

#include <QWidget>

namespace Slide
{
// Shows or hides BAR over a moment, FULL high. At once if its window isn't on
// screen, or if ATONCE. Bars paint from their lower edge, so they come out from
// under the toolbar.
void bar(QWidget* bar, bool on, int full, bool atOnce);
} // namespace Slide

// Holds the sidebar, which keeps its width while the drawer is pulled out.
class Drawer : public QWidget
{
    Q_OBJECT
  public:
    explicit Drawer(QWidget* content, QWidget* parent = nullptr);
    void slide(bool on, int full, bool atOnce);

  protected:
    void resizeEvent(QResizeEvent* e) override;

  private:
    void setFree();
    void pull(int width);

    QWidget* m_content;
    int m_full = 0; // while it slides
};
