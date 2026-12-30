// How a browser window is put together in each version of the system. Colours and
// controls come from the Aqua library; what's here is which parts there are, where
// they go, and how they behave.
//
// To add a version: give the library its Design, then add its Layout in Layout.cpp
// and name it in Layout::current(). Nothing else asks which version it is.
#pragma once

#include <QList>

struct Layout
{
    enum Part
    {
        Steps,
        Share,
        NewTab,
        Address,
        Downloads,
        Sites,
        SidebarButton,
        Overview,
        Space
    };
    enum StartStyle
    {
        Wall,
        Sheet,
        Favorites
    };

    // The toolbar, from left to right. Space takes what's left over.
    QList<Part> toolbar;
    // One row holds the window's buttons and the toolbar, and there's no title.
    bool oneRow = false;

    // The plus at the end of the tab bar stays in the window's corner without one.
    bool cornerPlus = false;

    // The address field: only the site's name, in the middle, while it isn't edited;
    // what share of the window it takes, in the window's middle (0: all that's left);
    // progress as a line, or as a filled field.
    bool siteOnly = false;
    double addressShare = 0;
    bool progressLine = false;

    bool boldTabs = true;

    // The sidebar.
    int sidebarRow = 18;
    bool blueSidebarTabs = false;

    // The bookmarks bar.
    bool startsWithBookmarksBar = true;
    // At its left end: buttons for the sidebar and the start page.
    bool barButtons = false;
    bool centredBookmarks = false;
    bool boldBookmarks = true;

    // The start page: a curved wall of pages, pages side by side, or bookmarks' icons.
    StartStyle start = Sheet;

    static const Layout& current();
};
