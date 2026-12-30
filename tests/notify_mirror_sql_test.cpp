// Includes the real query and parser, but supplies only a SQLite in-memory
// database. Never invokes Db(), NotifStamp(), AppNameOf() or ReadNotifs().
#include "../src/sys_notifs.cpp"
#include <cassert>
#include <iostream>

int main() {
    sqlite3* db=nullptr;
    assert(sqlite3_open(":memory:",&db)==SQLITE_OK);
    auto exec=[&](const char* sql){assert(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)==SQLITE_OK);};
    exec("CREATE TABLE NotificationHandler(RecordId INTEGER PRIMARY KEY, PrimaryId TEXT);"
         "CREATE TABLE Notification(Id INTEGER PRIMARY KEY, HandlerId INTEGER, ArrivalTime INTEGER, Type TEXT, ExpiryTime INTEGER, Payload TEXT, [Order] INTEGER);"
         "INSERT INTO NotificationHandler VALUES(1,'Fixture.App');");
    assert(sys::HighWater(db)==0);
    exec("INSERT INTO Notification VALUES(10,1,100,'toast',0,'<toast><binding><text>old title</text></binding></toast>',0);"
         "INSERT INTO Notification VALUES(11,1,100,'toast',0,'<toast><binding><image/></binding></toast>',0);"
         "INSERT INTO Notification VALUES(99,1,100,'tile',0,'ignored',0);");
    assert(sys::HighWater(db)==11); // initial baseline only, skips all pre-start history
    exec("INSERT INTO Notification VALUES(12,1,200,'toast',0,'<toast launch=\"fixture:unused\"><binding><text>new title</text><text>new &amp; body</text><image placement=\"appLogoOverride\" src=\"ms-appx:///logo.png\"/></binding></toast>',0);"
         "INSERT INTO Notification VALUES(13,1,200,'toast',0,'<toast><binding><image/></binding></toast>',0);"
         "INSERT INTO Notification VALUES(14,1,200,'toast',1,'<toast><binding><text>expired</text></binding></toast>',0);");
    bool ok=false;
    int64_t high=11;
    auto fresh=sys::Query(db,20,ok,high,&high);
    assert(ok&&high==13&&fresh.size()==1&&fresh.front().id==12);
    assert(fresh.front().title==L"new title"&&fresh.front().body==L"new & body");
    assert(fresh.front().launch.empty()&&fresh.front().image.empty()); // mirror never resolves payload paths
    fresh=sys::Query(db,20,ok,high,&high);
    assert(ok&&fresh.empty()&&high==13);
    // Newest ID order, not misleading arrival timestamps; bounded burst.
    exec("INSERT INTO Notification VALUES(15,1,999,'toast',0,'<toast><binding><text>first</text></binding></toast>',0);"
         "INSERT INTO Notification VALUES(16,1,100,'toast',0,'<toast><binding><text>second</text></binding></toast>',0);"
         "INSERT INTO Notification VALUES(17,1,100,'toast',0,'<toast><binding><text>third</text></binding></toast>',0);");
    fresh=sys::Query(db,2,ok,high,&high);
    assert(ok&&high==17&&fresh.size()==2&&fresh[0].id==17&&fresh[1].id==16);
    exec("DROP TABLE Notification");
    fresh=sys::Query(db,20,ok,high,&high);
    assert(!ok&&high==17&&fresh.empty()&&sys::HighWater(db)<0);
    assert(sqlite3_close(db)==SQLITE_OK);
    std::cout<<"Synthetic SQLite notification high-water/active delta, no image/launch processing, bounded burst and failure: PASS\n";
}