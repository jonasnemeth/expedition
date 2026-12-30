#include "Layout.h"

#include "AquaTheme.h"

static Layout mountainLion()
{
    Layout l;
    l.toolbar = {Layout::Steps, Layout::Share, Layout::Address, Layout::Downloads};
    l.joinedField = true;
    l.engineInField = true;
    l.alwaysDownloads = true;
    l.seamlessBars = true;
    l.barTabButtons = true;
    l.pagesInRow = true;
    l.classicPanes = true;
    l.classicErrors = true;
    l.barButtons = true;
    l.start = Layout::Wall;
    return l;
}

static Layout mavericks()
{
    Layout l = mountainLion();
    l.progressLine = true;
    l.greySidebar = true;
    l.start = Layout::Sheet;
    return l;
}

static Layout mojave()
{
    Layout l;
    l.toolbar = {Layout::Steps, Layout::SidebarButton, Layout::Space, Layout::Address, Layout::Space, Layout::Downloads,
        Layout::Share, Layout::Overview};
    l.cornerPlus = true;
    l.oneRow = true;
    l.siteOnly = true;
    l.addressShare = 0.41;
    l.progressLine = true;
    l.boldTabs = false;
    l.sidebarRow = 22;
    l.blueSidebarTabs = true;
    l.startsWithBookmarksBar = false;
    l.centredBookmarks = true;
    l.boldBookmarks = false;
    l.start = Layout::Favorites;
    return l;
}

const Layout& Layout::current()
{
    static const Layout layouts[] = {mountainLion(), mavericks(), mojave()};
    switch (Aqua::Theme::design())
    {
    case Aqua::Design::Mojave:
        return layouts[2];
    case Aqua::Design::Mavericks:
        return layouts[1];
    case Aqua::Design::SnowLeopard:
        break; // the library's name for its oldest design
    }
    return layouts[0];
}
