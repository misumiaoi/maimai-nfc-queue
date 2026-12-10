#include <assert.h>
#include <string>
#include <Preferences.h>
#include "../src/main.cpp"

bool CardReader::begin(){return true;}
CardReadResult CardReader::poll(){return {};}
bool CardReader::isCardPresent(){return false;}
void QueueDisplay::begin(){}
void QueueDisplay::render(const QueueManager&,const char*){fakeNow+=100;}
void QueueDisplay::showFatal(const char*){}

static void remote(const char* id,uint32_t revision,const char* action) {
  char line[128];
  snprintf(line,sizeof(line),"MQCMD %s %s %lu %lu %s",id,g_boot,
    static_cast<unsigned long>(revision),static_cast<unsigned long>(millis()+5000),action);
  handleRemote(line);
}
int main(){
  setup();assert(g_ready);
  CardId a{1,"123456"},b{2,"654321"},c{3,"123457"};
  onCard(a);onCard(b);
  assert(g_revision==2&&g_queue.size()==2);
  remote("00000000000000000000000000000001",2,"remove_head");
  assert(g_queue.size()==1&&g_revision==3);
  remote("00000000000000000000000000000001",2,"remove_head");
  assert(g_queue.size()==1&&g_revision==3); // ACK loss must not remove twice.
  remote("00000000000000000000000000000002",2,"clear");
  assert(g_queue.size()==1); // Old revision cannot delete a changed queue.
  assert(Serial.output.find("stale_queue")!=std::string::npos);
  onCard(c);
  const uint32_t before=g_revision;
  releaseAt=millis()+4000;pollButton();
  assert(g_queue.size()==1&&g_revision==before+1); // Local button also changes version.
  Preferences::failWrite=true;
  remote("00000000000000000000000000000003",g_revision,"clear");
  assert(g_queue.size()==1&&!g_ready&&g_revision==before+1);
  assert(Serial.output.find("storage_error")!=std::string::npos);
  assert(Serial.output.find("\"ready\":false")!=std::string::npos);
  Preferences::failWrite=false;
  Preferences::data.erase("salt");
  uint64_t salt=0;
  assert(!g_storage.loadOrCreateSalt(salt)); // Never replace a lost salt under an old queue.
  puts("device remote-control tests passed");
}
