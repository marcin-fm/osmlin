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
 QMetaObject::invokeMethod(map,"showLinkedPlace",Q_ARG(QPointF,QPointF(0,0)),Q_ARG(int,15));
 QTest::qWait(1600);
 bool pan=qEnvironmentVariable("PASS").endsWith("reverse");
 t.press(0,{pan?65:135,270},w).commit();QTest::qWait(65);
 if(pan)for(int i=1;i<=14;i++){t.move(0,{65+5*i,270},w).commit();QTest::qWait(22);}
 note(1);out<<"initialAngle "<<map->property("azimuth").toDouble()<<Qt::endl;
 t.stationary(0).press(1,{225,270},w).commit();QTest::qWait(60);
 const QString gesture=qEnvironmentVariable("GESTURE");
 const bool translation=gesture=="translation";
 const bool fast=gesture.startsWith("fast");
 for(int i=1;i<=16;i++){
  const int dx=translation?4*i:-2*i, dy=translation?0:(fast?i:6*i);
  const int otherDx=translation?4*i:2*i;
  t.move(0,{135+dx,270+dy},w).move(1,{225+otherDx,270-dy},w).commit();
  QTest::qWait(gesture=="fast"?1:50);
 }
 QTest::qWait(550);note(2);out<<map->property("azimuth").toDouble()<<Qt::endl;
 const QPoint end0=translation?QPoint(199,270):QPoint(103,270+(fast?16:96));
 const QPoint end1=translation?QPoint(289,270):QPoint(257,270-(fast?16:96));
 t.release(0,end0,w).release(1,end1,w).commit();QTest::qWait(550);note(3);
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
for gesture in mixed fast fastpaced translation; do
for pass in reverse control; do
 if [[ $pass = eng ]];then sed -i 's/preferredLocale=ar/preferredLocale=en/' "$s/config/osmlin/osmlin.conf";fi
 if [[ $pass = de ]];then sed -i "s/preferredLocale=en/preferredLocale=de/" "$s/config/osmlin/osmlin.conf";fi
 rm -f "$s/config/osmlin/osmlin.conf"
 printf "[firstRun]\ncompleted=true\n" > "$s/config/osmlin/osmlin.conf"
 dbus-run-session -- bash scripts/test-headless.sh "$b" --executable timeout 60 env PASS="${gesture}-$pass" GESTURE="$gesture" QT_QUICK_CONTROLS_MOBILE=1 QT_PLUGIN_PATH="$s" OSMLIN_BREEZE_PREVIEW=light "$s/app/bin/osmlin" -plugin uxprobe "${args[@]}" > "$o/$gesture-$pass.log" 2>&1 || { tail -25 "$o/$gesture-$pass.log"; exit 1; }
 true
done
done

for gesture in mixed fast fastpaced translation; do
 python3 "$OSMLIN_SOURCE_DIR/tests/mapview/map/gesture-replay/assert-pair.py" "$o/$gesture-control.focus" "$o/$gesture-reverse.focus" "$gesture"
done
