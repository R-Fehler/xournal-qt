/*
 * xournal-qt: what lies in a grid under a finger that starts sideways (TouchAxisLock, qt/docs/features/scrolling.md): a
 * strip that scrolls sideways itself is swiped as before, a press on anything else is let go.
 *
 * @license GNU GPLv2 or later
 */
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <gtest/gtest.h>

#include "TouchAxisLock.h"

namespace {
class TouchAxisLockTest: public ::testing::Test {
protected:
    void SetUp() override {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            Window {
                width: 400; height: 400; visible: true
                Flickable {
                    objectName: "list"
                    anchors.fill: parent
                    contentHeight: 2000
                    ListView {
                        objectName: "strip"
                        width: 400; height: 180
                        orientation: ListView.Horizontal
                        model: 20
                        delegate: MouseArea { width: 100; height: 180; onClicked: list.taps++ }
                    }
                    MouseArea { y: 200; width: 400; height: 1800; onClicked: list.taps++ }
                    id: list
                    property int taps: 0
                }
            })", QUrl());
        window.reset(qobject_cast<QQuickWindow*>(component.create()));
        ASSERT_NE(window, nullptr) << component.errorString().toStdString();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(window.get()));
        list = window->findChild<QQuickItem*>("list");
        strip = window->findChild<QQuickItem*>("strip");
        lock.setFlickable(list);
    }
    void swipe(QPoint at, QPoint step, int steps = 12) {
        QTest::touchEvent(window.get(), finger()).press(1, at);
        for (int i = 0; i < steps; ++i) {
            QTest::qWait(8);
            at += step;
            QTest::touchEvent(window.get(), finger()).move(1, at);
        }
        QTest::touchEvent(window.get(), finger()).release(1, at);
        QTest::qWait(8);
    }
    static QPointingDevice* finger() {
        static QPointingDevice* device = QTest::createTouchDevice();
        return device;
    }

    QQmlEngine engine;
    std::unique_ptr<QQuickWindow> window;
    QQuickItem* list = nullptr;
    QQuickItem* strip = nullptr;
    xqt::TouchAxisLock lock;
};
}  // namespace

TEST_F(TouchAxisLockTest, aStripInTheGridIsSwipedSideways) {
    swipe({300, 100}, {-12, 0});
    EXPECT_GT(strip->property("contentX").toDouble(), 60);
    EXPECT_EQ(list->property("contentY").toDouble(), 0);
    EXPECT_EQ(list->property("taps").toInt(), 0);
    EXPECT_TRUE(list->property("interactive").toBool());
}

TEST_F(TouchAxisLockTest, aSidewaysSwipeIsNoTap) {
    swipe({300, 300}, {-12, 0});
    EXPECT_EQ(list->property("taps").toInt(), 0);
    swipe({300, 300}, {0, 0}, 2);
    EXPECT_EQ(list->property("taps").toInt(), 1) << "a tap still is";
}
