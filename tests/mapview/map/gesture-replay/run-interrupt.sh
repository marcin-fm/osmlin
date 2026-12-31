#!/bin/bash
set -euo pipefail
b=$OSMLIN_BUILD_DIR
s=$(mktemp -d "$b/uxprobe.XXXXXX")
o=$OSMLIN_ARTIFACTS_DIR
export HOME="$s/home" XDG_CONFIG_HOME="$s/config" XDG_CACHE_HOME="$s/cache" XDG_DATA_HOME="$s/data" XDG_STATE_HOME="$s/state" DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent OSMLIN_RUNTIME_PARENT="$s"
mkdir -p "$s"/{home,config/osmlin,cache,data,state,generic}
printf '[firstRun]\ncompleted=true\n' > "$s/config/osmlin/osmlin.conf"
cmake --install "$b" --prefix "$s/app" --component Runtime > "$o/install.txt"
cat > "$s/probe.cpp" <<'CPP'
#include <QGenericPlugin>
#include <QSignalSpy>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTest>
#include <QTimer>
#include <QSettings>
#include <QGuiApplication>
class Probe:public QGenericPlugin {
 Q_OBJECT
 Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "keys.json")
public:
 QObject *create(const QString &,const QString &) override{
 QTimer::singleShot(3000, qApp, []{
 QQuickWindow*w=nullptr;
 for(auto win:qGuiApp->topLevelWindows()) if(win->isVisible() && qobject_cast<QQuickWindow*>(win))w=qobject_cast<QQuickWindow*>(win);
 if(!w)qFatal("No visible app");
 QString prefix=qEnvironmentVariable("OSMLIN_ARTIFACTS_DIR")+"/"+qEnvironmentVariable("PASS");
 QFile log(prefix+".focus");log.open(QIODevice::WriteOnly);QTextStream out(&log);
 auto snap=[&](QString tag){QTest::qWait(550);auto f=w->activeFocusItem();out<<tag<<" "<<w->width()<<" "<<w->height()<<" rtl="<<qGuiApp->isRightToLeft()<<" "<<(f?f->metaObject()->className():"none")<<" "<<(f?f->objectName():"")<<" "<<(f?f->property("text").toString():"")<<Qt::endl;w->grabWindow().save(prefix+tag+".png");};
 auto key=[&](Qt::Key k,Qt::KeyboardModifiers m=Qt::NoModifier){QTest::keyClick(w,k,m);QTest::qWait(140);};
 auto click=[&](int x,int y){QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,QPoint(x,y));QTest::qWait(420);};
 w->resize(1090,710);snap("00");
 if(qEnvironmentVariable("PASS")=="setup"){
 QSettings cfg;cfg.setValue("localization/preferredLocale","ar");cfg.sync();
 } else {
 w->resize(360,580);QTest::qWait(400);auto dev=QTest::createTouchDevice();
 auto tap=[&](QPoint xy){QTest::touchEvent(w,dev).press(0,xy,w).commit();QTest::qWait(70);QTest::touchEvent(w,dev).release(0,xy,w).commit();QTest::qWait(500);};
 auto scroll=[&](){QTest::touchEvent(w,dev).press(0,QPoint(220,455),w).commit();for(int y=445;y>=115;y-=10){QTest::touchEvent(w,dev).move(0,QPoint(220,y),w).commit();QTest::qWait(12);}QTest::qWait(180);QTest::touchEvent(w,dev).release(0,QPoint(220,115),w).commit();QTest::qWait(400);};
 auto hit=[&](QString name){for(auto x:w->findChildren<QQuickItem*>(name)){auto xy=x->mapToScene(x->boundingRect().center()).toPoint();out<<name<<" "<<xy.x()<<" "<<xy.y()<<" "<<x->isVisible()<<Qt::endl;if(x->isVisible() && xy.y()>45 && xy.y()<w->height()-40){tap(xy);return true;}}return false;};
 QQuickItem *map=nullptr;for(auto x:w->findChildren<QQuickItem*>())if(x->property("center").isValid()&&x->property("zoom").isValid())map=x;
 if (!map || !map->property("mapAvailable").toBool()) qFatal("Map fixture unavailable");
 auto note=[&](int i){auto p=map->property("center").toPointF();out.setRealNumberPrecision(12);out<<i<<" "<<p.x()<<" "<<p.y()<<" "<<map->property("zoom").toDouble()<<Qt::endl;};
 auto t=QTest::touchEvent(w,dev,false);
 QMetaObject::invokeMethod(map,"showLinkedPlace",Q_ARG(QPointF,QPointF(0,0)),Q_ARG(int,15)); QTest::qWait(1600);
 w->resize(720,1000);QTest::qWait(1000);
 QSignalSpy selected(map, SIGNAL(mapPointSelected(QPointF))); QSignalSpy poi(map, SIGNAL(poiSelected(QPointF,QString,QString,bool,QVariantMap)));
 out<<"spies "<<selected.isValid()<<" "<<poi.isValid()<<Qt::endl;
 QPoint pos(135,270), moved=pos+QPoint(80,60); QString mode=qEnvironmentVariable("MODE"); QQuickWindow other; QObject *popup=nullptr;
 if(mode=="window") { w->requestActivate();QTest::qWait(700);out<<"window-before "<<w->isActive()<<Qt::endl; }
 if(mode=="popup") { auto engine=qmlEngine(map); QQmlComponent component(engine);component.setData("import QtQuick; import QtQuick.Controls; Popup { modal: true; width: 100; height: 100 }",QUrl()); popup=component.create();if(!popup)qFatal("popup create failed"); popup->setProperty("parent",QVariant::fromValue(w->contentItem())); }
 auto state=[&](QString tag){auto p=map->property("center").toPointF();out<<tag<<" eligible="<<map->property("secondTapEligible").toBool()<<" dragging="<<map->property("doubleTapDragging").toBool()<<" pending="<<map->property("pendingTapValid").toBool()<<" zoom="<<map->property("zoom").toDouble()<<" center="<<p.x()<<","<<p.y()<<Qt::endl;};
 t.press(0,pos,w).commit();t.release(0,pos,w).commit();QTest::qWait(80);t.press(0,pos,w).commit();QTest::qWait(100);t.move(0,moved,w).commit();QTest::qWait(800);state("active");
 if(mode=="disable") map->setEnabled(false); else if(mode=="hide") map->setVisible(false); else if(mode=="window") { other.resize(100,100); other.show(); other.requestActivate(); } else if(mode=="popup") QMetaObject::invokeMethod(popup,"open");
 QTest::qWait(800);state("interrupted");out<<"window-after "<<w->isActive()<<" popup-visible "<<(popup?popup->property("visible").toBool():false)<<" blocking "<<map->property("blockingPopupVisible").toBool()<<Qt::endl;t.move(0,moved+QPoint(0,40),w).commit();QTest::qWait(800);state("inactive-move");
 if(mode=="disable") map->setEnabled(true); else if(mode=="hide") map->setVisible(true); else if(mode=="window") w->requestActivate(); else if(mode=="popup") QMetaObject::invokeMethod(popup,"close");
 QTest::qWait(400);state("reactivated");t.move(0,moved+QPoint(0,60),w).commit();QTest::qWait(800);state("reactivated-move");t.release(0,moved+QPoint(0,60),w).commit();QTest::qWait(1000);state("released");out<<"selections "<<selected.size()<<" "<<poi.size()<<Qt::endl;
 t.press(0,pos,w).commit();t.release(0,pos,w).commit();QTest::qWait(80);t.press(0,pos,w).commit();t.move(0,moved,w).commit();QTest::qWait(800);state("fresh-active");t.release(0,moved,w).commit();QTest::qWait(800);state("fresh-release");
 }
 qGuiApp->quit();
 });
 return new QObject(this);
 }
};
#include "probe.moc"
CPP
echo '{"Keys":["uxprobe"]}' > "$s/keys.json"
/usr/lib64/qt6/libexec/moc $(pkg-config --cflags Qt6Quick Qt6Test) "$s/probe.cpp" -o "$s/probe.moc"
g++ -std=c++20 -shared -fPIC "$s/probe.cpp" -o "$s/generic/libuxprobe.so" $(pkg-config --cflags --libs Qt6Quick Qt6Test)
args=()
if [[ -f ${OSMLIN_TEST_MONACO:-} ]]; then args+=("$OSMLIN_TEST_MONACO");elif [[ -d ${OSMLIN_TEST_MONACO:-} ]]; then args+=("$OSMLIN_TEST_MONACO"/*.obf);fi
echo "fixture ${args[*]}"
for order in disable hide window popup; do
 rm -f "$s/config/osmlin/osmlin.conf"
 printf '[firstRun]\ncompleted=true\n' > "$s/config/osmlin/osmlin.conf"
 dbus-run-session -- bash scripts/test-headless.sh "$b" --executable timeout 60 env PASS="interrupt-$order" MODE="$order" QT_QUICK_CONTROLS_MOBILE=1 QT_PLUGIN_PATH="$s" OSMLIN_BREEZE_PREVIEW=light "$s/app/bin/osmlin" -plugin uxprobe "${args[@]}" > "$o/control-$order.log" 2>&1 || { tail -25 "$o/control-$order.log"; exit 1; }
done
python3 - "$o" <<'PY'
import pathlib, re, sys
for mode in ('disable', 'hide', 'window', 'popup'):
    text = (pathlib.Path(sys.argv[1]) / f'interrupt-{mode}.focus').read_text()
    assert 'spies 1 1' in text and 'selections 0 0' in text, (mode, text)
    if mode == 'window': assert 'window-before 1' in text and 'window-after 0' in text, text
    if mode == 'popup': assert 'popup-visible 1 blocking 1' in text, text
    states = {}
    for tag, eligible, dragging, pending, zoom in re.findall(r'^(\S+) eligible=(\d) dragging=(\d) pending=(\d) zoom=([\d.]+)', text, re.M):
        states[tag] = (int(eligible), int(dragging), int(pending), float(zoom))
    assert states['active'][:2] == (1, 1), (mode, states)
    z = states['active'][3]
    for tag in ('interrupted', 'inactive-move', 'reactivated', 'reactivated-move', 'released'):
        assert states[tag][:3] == (0, 0, 0) and abs(states[tag][3] - z) < 0.02, (mode, tag, states)
    assert states['fresh-active'][:2] == (1, 1), (mode, states)
    assert abs(states['fresh-active'][3] - z) > 0.1, (mode, states)
    assert states['fresh-release'][:2] == (0, 0), (mode, states)
    print(mode, 'PASS')
PY
