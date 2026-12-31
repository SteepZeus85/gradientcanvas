// Service simulation: netsim <plugin> <ram_hw_ms> <echo mode> <seconds>
#include "fake.h"
#include <QPluginLoader>
#include <QPushButton>
int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    int hw = atoi(argv[2]), echo = atoi(argv[3]), secs = atoi(argv[4]);
    FakeController ram("RAM", "SMBus", hw, echo), aura("Aura", "USB", 8, echo);
    ram.AddZone("DRAM", ZONE_TYPE_LINEAR, 20); aura.AddZone("ARGB", ZONE_TYPE_LINEAR, 50);
    FakeAPI api; api.list = { &ram, &aura }; api.quiet = true;
    QPluginLoader loader(argv[1]);
    auto* plugin = qobject_cast<OpenRGBPluginInterface*>(loader.instance());
    plugin->Load(&api);
    QWidget* w = plugin->GetWidget(); w->show();
    for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text() == "Add all") b->click();
    for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text().contains("Play")) b->click();
    Pump(secs * 1000);
    printf("  over %ds: RAM %5.1f fps (queue %3d, lag %5.0f ms) | fans/strips %5.1f fps (queue %3d, lag %4.0f ms)\n", secs,
           ram.applied / (double)secs, ram.QueueLen(), ram.lag_ms.load(), aura.applied / (double)secs, aura.QueueLen(), aura.lag_ms.load());
    plugin->Unload();
    return 0;
}
