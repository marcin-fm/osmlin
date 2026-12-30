#!/bin/bash
# Remote builder --script replay; uses an isolated profile and synthetic help cache.
set -euo pipefail
b=$OSMLIN_BUILD_DIR
s=$(mktemp -d "$b/uxprobe.XXXXXX")
o=$OSMLIN_ARTIFACTS_DIR
export https_proxy=http://127.0.0.1:1 http_proxy=http://127.0.0.1:1 HOME="$s/home" XDG_CONFIG_HOME="$s/config" XDG_CACHE_HOME="$s/cache" XDG_DATA_HOME="$s/data" XDG_STATE_HOME="$s/state" DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent OSMLIN_RUNTIME_PARENT="$s"
mkdir -p "$s"/{home,config/osmlin,cache,data,state,generic}
printf '[firstRun]\ncompleted=true\n' > "$s/config/osmlin/osmlin.conf"
python3 - "$s/data/short/osmlin/osmlin/help-cache" <<'CACHE'
import sys,hashlib,pathlib,json
p=pathlib.Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True)
def write(k,v): (p/hashlib.sha256(k.encode()).hexdigest()).write_text(v)
write('index',json.dumps({'articles':[{'label':'Walking guide','level':2}]+[{'level':3,'label':'Trail map '+str(i),'url':'/docs/user/maps/'} for i in range(1,17)]}))
write('https://osmand.net/docs/user/maps/','<article><h1>Trail map</h1>'+''.join('<p>Trail section '+str(i)+'</p>' for i in range(1,22))+'<p><a href="../tracks/">Read the track guide</a></p></article>')
write('https://osmand.net/docs/user/tracks/','<article><h1>Track guide</h1><p>Recording a walk.</p>'+'<p>Sample directions for recording a route.</p>'*30+'</article>')
CACHE
cmake --install "$b" --prefix "$s/app" --component Runtime > "$o/install.txt"
cat > "$s/probe.cpp" <<'CPP'
#include <QGenericPlugin>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTest>
#include <QTimer>
#include <QSettings>
#include <QGuiApplication>
#include <QJSValue>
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
 w->resize(320,530);QTest::qWait(500);auto action=w->findChild<QObject*>("helpAction");if(action)QMetaObject::invokeMethod(action,"trigger");snap("help");QTest::qWait(1500);snap("ready");std::function<bool(QQuickItem*,QString)> pick=[&](QQuickItem*x,QString n){if(!x->isVisible())return false;if(x->objectName()==n){auto p=x->mapToScene(x->boundingRect().center()).toPoint();out<<n<<" "<<p.y()<<Qt::endl;if(p.y()>79&&p.y()<467){tap(p);return true;}}for(auto child:x->childItems())if(pick(child,n))return true;return false;};tap({95,63});key(Qt::Key_M);key(Qt::Key_A);key(Qt::Key_P);snap("search");scroll();snap("results");std::function<QQuickItem*(QQuickItem*,QString)> findVisual=[&](QQuickItem*x,QString n)->QQuickItem*{if(x->objectName()==n)return x;for(auto child:x->childItems())if(auto r=findVisual(child,n))return r;return nullptr;};auto page=w->findChild<QObject*>("helpPage");auto list=qobject_cast<QQuickItem*>(page->property("flickable").value<QObject*>());if(!list)qFatal("Missing results list");auto result=findVisual(list,"helpTopic15");if(!result || result->property("text").toString()!="Trail map 16")qFatal("Missing or incorrect result");QRectF bounds(result->mapToScene(QPointF(0,0)),result->size());QRectF viewport(list->mapToScene(QPointF(0,0)),list->size());QRectF clipped=bounds.intersected(viewport);const qreal resultBefore=bounds.y();out<<"RESULT_BEFORE "<<bounds.y()<<" clipped "<<clipped.x()<<" "<<clipped.y()<<" "<<clipped.width()<<" "<<clipped.height()<<Qt::endl;if(clipped.height()<20)qFatal("Result clipped");if(pick(list,"helpTopic15")){snap("article");if(!page->property("readerUrl").toString().contains("/docs/user/maps/"))qFatal("Article did not open");for(int k=0;k<3;k++){scroll();snap("a"+QString::number(k));}auto view=qobject_cast<QQuickItem*>(page->property("flickable").value<QObject*>());if(!view)qFatal("Missing article viewport");out<<"BEFORE contentY="<<view->property("contentY").toReal()<<" height="<<view->property("height").toReal()<<" contentHeight="<<view->property("contentHeight").toReal()<<Qt::endl;if(!view->property("atYEnd").toBool())qFatal("Not at article end");QVariant before; if(!QMetaObject::invokeMethod(page,"capturePassage",Q_RETURN_ARG(QVariant,before)))qFatal("Cannot capture before rotation"); int beforePos=before.value<QJSValue>().property("position").toInt();out<<"PASSAGE_BEFORE "<<beforePos<<Qt::endl;if(beforePos<80)qFatal("Article not scrolled to later passage");snap("before-rotation"); int count=0;bool pending=false;auto connection=QObject::connect(view,&QQuickItem::widthChanged,w,[&](){++count;pending=!page->property("pendingPosition").isNull();out<<"WIDTH_EVENT "<<count<<" width="<<view->width()<<" window="<<w->width()<<"x"<<w->height()<<" viewportHeight="<<view->height()<<" contentY="<<view->property("contentY").toReal()<<" origin="<<view->property("originY").toReal()<<" contentHeight="<<view->property("contentHeight").toReal()<<" topMargin="<<view->property("topMargin").toReal()<<" bottomMargin="<<view->property("bottomMargin").toReal()<<" lower="<<(view->property("originY").toReal()-view->property("topMargin").toReal())<<" upper="<<(view->property("originY").toReal()+view->property("contentHeight").toReal()-view->height()+view->property("bottomMargin").toReal())<<" pending="<<pending<<Qt::endl;});if(qEnvironmentVariable("MODE")=="rapid"){QTimer::singleShot(0,w,[&](){w->resize(420,420);});QTimer::singleShot(0,w,[&](){w->resize(480,350);});QTimer::singleShot(0,w,[&](){w->resize(580,258);});}else w->resize(580,258);QTest::qWait(3000);QObject::disconnect(connection);QVariant result;QMetaObject::invokeMethod(page,"capturePassage",Q_RETURN_ARG(QVariant,result));out<<"WIDTH_RESULT mode="<<qEnvironmentVariable("MODE")<<" count="<<count<<" before="<<beforePos<<" final="<<result.value<QJSValue>().property("position").toInt()<<" offset="<<result.value<QJSValue>().property("offset").toNumber()<<" end="<<view->property("atYEnd").toBool()<<" width="<<view->width()<<" window="<<w->width()<<"x"<<w->height()<<" viewportHeight="<<view->height()<<" contentY="<<view->property("contentY").toReal()<<" origin="<<view->property("originY").toReal()<<" contentHeight="<<view->property("contentHeight").toReal()<<" topMargin="<<view->property("topMargin").toReal()<<" bottomMargin="<<view->property("bottomMargin").toReal()<<" lower="<<(view->property("originY").toReal()-view->property("topMargin").toReal())<<" upper="<<(view->property("originY").toReal()+view->property("contentHeight").toReal()-view->height()+view->property("bottomMargin").toReal())<<" pending="<<!page->property("pendingPosition").isNull()<<Qt::endl;if(!count || view->width()!=580 || w->width()!=580 || w->height()!=258 || !page->property("pendingPosition").isNull())qFatal("Resize did not settle");if(result.value<QJSValue>().property("position").toInt()!=beforePos || qAbs(result.value<QJSValue>().property("offset").toNumber()-before.value<QJSValue>().property("offset").toNumber())>1)qFatal("Queued resize lost the reading passage");const qreal oldY=view->property("contentY").toReal();QWheelEvent wheel(QPointF(250,120),QPointF(250,120),QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QCoreApplication::sendEvent(w,&wheel);QTest::qWait(500);out<<"SCROLL_RESULT old="<<oldY<<" new="<<view->property("contentY").toReal()<<" remaining="<<(view->property("originY").toReal()+view->property("contentHeight").toReal()-view->height()+view->property("bottomMargin").toReal()-view->property("contentY").toReal())<<Qt::endl;for(int i=0;i<20;i++){QWheelEvent e(QPointF(250,120),QPointF(250,120),QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QCoreApplication::sendEvent(w,&e);QTest::qWait(30);}QTest::qWait(500);QVariant endpos;QMetaObject::invokeMethod(page,"capturePassage",Q_RETURN_ARG(QVariant,endpos));out<<"REACH_END contentY="<<view->property("contentY").toReal()<<" end="<<view->property("atYEnd").toBool()<<" position="<<endpos.value<QJSValue>().property("position").toInt()<<" remaining="<<(view->property("originY").toReal()+view->property("contentHeight").toReal()-view->height()+view->property("bottomMargin").toReal()-view->property("contentY").toReal())<<Qt::endl;if(!view->property("atYEnd").toBool())qFatal("Article end is unreachable");snap("width-result");}
 }
 qGuiApp->quit();
 });
 return new QObject(this);
 }
};
#include "probe.moc"
CPP
echo '{"Keys":["uxprobe"]}' > "$s/keys.json"
/usr/lib64/qt6/libexec/moc $(pkg-config --cflags Qt6Quick Qt6Test Qt6Positioning) "$s/probe.cpp" -o "$s/probe.moc"
g++ -std=c++20 -shared -fPIC "$s/probe.cpp" -o "$s/generic/libuxprobe.so" $(pkg-config --cflags --libs Qt6Quick Qt6Test Qt6Positioning)
args=()
if [[ -f ${OSMLIN_TEST_MONACO:-} ]]; then args+=("$OSMLIN_TEST_MONACO");elif [[ -d ${OSMLIN_TEST_MONACO:-} ]]; then args+=("$OSMLIN_TEST_MONACO"/*.obf);fi
echo "fixture ${args[*]}"
for pass in direct rapid; do
 export MODE="$pass"
 mkdir -p "$s/data/$pass/osmlin/osmlin"
 cp -a "$s/data/short/osmlin/osmlin/help-cache" "$s/data/$pass/osmlin/osmlin/"
 export XDG_DATA_HOME="$s/data/$pass" XDG_STATE_HOME="$s/state/$pass" XDG_CACHE_HOME="$s/cache/$pass" HOME="$s/home/$pass"
 mkdir -p "$HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME"
 if [[ $pass = eng ]];then sed -i 's/preferredLocale=ar/preferredLocale=en/' "$s/config/osmlin/osmlin.conf";fi
 if [[ $pass = de ]];then sed -i "s/preferredLocale=en/preferredLocale=de/" "$s/config/osmlin/osmlin.conf";fi
 rm -f "$s/config/osmlin/osmlin.conf"
 printf "[firstRun]\ncompleted=true\n" > "$s/config/osmlin/osmlin.conf"
 dbus-run-session -- bash scripts/test-headless.sh "$b" --executable timeout 60 env PASS="$pass" QT_QUICK_CONTROLS_MOBILE=1 QT_PLUGIN_PATH="$s" OSMLIN_BREEZE_PREVIEW=dark "$s/app/bin/osmlin" -plugin uxprobe "${args[@]}" > "$o/$pass.log" 2>&1 || { tail -25 "$o/$pass.log"; exit 1; }
 true
done
