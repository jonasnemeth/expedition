// How a page looked when it was last seen, for the overview of all tabs. Small, and
// packed, as there may be many. That takes a while, so it's done beside.
#pragma once

#include <QByteArray>
#include <QImage>
#include <memory>

class KeptPicture
{
  public:
    void keep(const QImage& now);
    QImage image() const;

  private:
    struct State
    {
        QImage fresh; // until it's packed
        QByteArray packed;
    };
    std::shared_ptr<State> m_state = std::make_shared<State>();
};
