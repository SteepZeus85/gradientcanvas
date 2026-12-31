// Two windows at once: prints device writes per 500 ms slot.  multi <plugin> <name> <run_ms> [take_control_at_ms]
#include "fake.h"
#include <QPluginLoader>
#include <QPushButton>
int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    const char* name = argv[2]; int run_ms = atoi(argv[3]); int take_at = argc > 4 ? atoi(argv[4]) : -1;
    FakeController strip("Strip", "USB", 0, 0); strip.AddZone("Strip", ZONE_TYPE_LINEAR, 30);
    FakeAPI api; api.list = { &strip }; api.quiet = true;
    QPluginLoader loader(argv[1]);
    auto* plugin = qobject_cast<OpenRGBPluginInterface*>(loader.instance());
    plugin->Load(&api);
    QWidget* w = plugin->GetWidget(); w->resize(1200, 700); w->show();
    for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text() == "Add all") b->click();
    for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text().contains("Play")) b->click();
    QElapsedTimer t; t.start(); int last = 0, slot = 0; bool took = false;
    while(t.elapsed() < run_ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        if(take_at >= 0 && !took && t.elapsed() >= take_at) {
            for(QPushButton* b : w->findChildren<QPushButton*>()) if(b->text() == "Control lights from this window") b->click();
            took = true;
        }
        if(t.elapsed() >= (slot + 1) * 500) { int now = strip.updates; printf("%d ", now - last); fflush(stdout); last = now; slot++; }
    }
    plugin->Unload(); printf("\n");
    return 0;
}
