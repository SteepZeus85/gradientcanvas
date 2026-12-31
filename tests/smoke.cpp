// Single window: plays, writes every device, sets Direct once, saves, cleans up.
#include "fake.h"
#include <QPluginLoader>
#include <QPushButton>
#include <QFile>
#include <QDir>
#define CHECK(c) do { if(!(c)) { printf("FAIL: %s (line %d)\n", #c, __LINE__); fails++; } else printf("ok:   %s\n", #c); } while(0)
int main(int argc, char** argv)
{
    QApplication app(argc, argv); int fails = 0;
    QDir().mkpath("plugins/settings");
    QFile old("plugins/settings/GradientCanvas.owner.oldTMP"); old.open(QIODevice::WriteOnly); old.write("x"); old.close();
    QFile::setPermissions(old.fileName(), QFile::permissions(old.fileName()));
    // make it look two minutes old
    { QFile f(old.fileName()); f.open(QIODevice::ReadWrite); f.setFileTime(QDateTime::currentDateTime().addSecs(-120), QFileDevice::FileModificationTime); }
    FakeController kb("Keyboard", "HID", 0, 0), strip("Strip", "USB", 0, 0);
    kb.AddZone("Keys", ZONE_TYPE_LINEAR, 60); strip.AddZone("Strip", ZONE_TYPE_LINEAR, 30);
    FakeAPI api; api.list = { &kb, &strip };
    QPluginLoader loader(argv[1]);
    auto* plugin = qobject_cast<OpenRGBPluginInterface*>(loader.instance());
    CHECK(plugin != nullptr); if(!plugin) { printf("%s\n", qPrintable(loader.errorString())); return 1; }
    printf("plugin: %s v%s\n", plugin->GetPluginInfo().Name.c_str(), plugin->GetPluginInfo().Version.c_str());
    plugin->Load(&api);
    QWidget* w = plugin->GetWidget(); w->resize(1300, 800); w->show(); Pump(300);
    CHECK(!QFile::exists(old.fileName()));
    CHECK(QFile::exists("plugins/settings/GradientCanvas.owner"));
    for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text() == "Add all") b->click();
    Pump(200); CHECK(kb.updates == 0);
    for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text().contains("Play")) b->click();
    Pump(1500);
    printf("updates in 1.5s: kb=%d strip=%d\n", kb.updates.load(), strip.updates.load());
    CHECK(kb.updates > 35 && strip.updates > 35);
    CHECK(kb.custom_mode_calls == 1 && strip.custom_mode_calls == 1);
    auto snap = strip.colors; Pump(300); CHECK(snap != strip.colors);
    CHECK(kb.Callbacks() == 1);
    plugin->ResourceManagerUpdated(RESOURCEMANAGER_UPDATE_REASON_DETECTION_STARTED);
    CHECK(kb.Callbacks() == 0);
    int before = kb.updates; Pump(300); CHECK(kb.updates == before);
    plugin->ResourceManagerUpdated(RESOURCEMANAGER_UPDATE_REASON_DETECTION_COMPLETE); Pump(400);
    CHECK(kb.updates > before && kb.Callbacks() == 1);
    Pump(1200);
    CHECK(QFile::exists("plugins/settings/GradientCanvas.json"));
    plugin->Unload();
    CHECK(kb.Callbacks() == 0);
    CHECK(!QFile::exists("plugins/settings/GradientCanvas.owner"));
    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
