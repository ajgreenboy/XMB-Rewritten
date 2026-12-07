#include "busy_escape.h"
#include "wifi_client.h"
#include <cstdio>

// Pad-only gaps (audit/PAD-ONLY-GAPS.md): the busy-page escape timing and the Wi-Fi join rules. Header-only logic, no Qt
// event loop. Build with -DXMB_PAD_ONLY_BUILD_TESTS=ON; exit code 0 = all pass.
int main() {
    int failures=0;
    const auto check=[&](bool ok,const char* what){if(!ok){std::fprintf(stderr,"FAIL: %s\n",what);++failures;}};
    using namespace xmb::padonly;
    check(!busyEscapeDue(true,false,true,0),"a fresh wait does not release Circle");
    check(!busyEscapeDue(true,false,true,kBusyEscapeMs-1),"just under the limit does not release Circle");
    check(busyEscapeDue(true,false,true,kBusyEscapeMs),"at the limit Circle releases the wait");
    check(busyEscapeDue(true,false,true,kBusyEscapeMs*10),"far past the limit still releases it");
    check(!busyEscapeDue(false,false,true,kBusyEscapeMs*2),"no busy page, nothing to escape");
    check(!busyEscapeDue(true,true,true,kBusyEscapeMs*2),"a message page is dismissed by the ordinary path");
    check(!busyEscapeDue(true,false,false,kBusyEscapeMs*2),"an unstarted clock never releases it");

    xmb::WifiNetwork net;net.ssid="Home";net.secured=true;net.auth="WPA2-PSK";
    check(xmb::canJoinFromPad(net),"a secured WPA2-PSK network is joinable");
    net.connected=true;
    check(!xmb::canJoinFromPad(net),"the connected network is not offered again");
    net.connected=false;net.secured=false;net.auth="Open";
    check(!xmb::canJoinFromPad(net),"an open network is not joinable (no profile for it)");
    net.secured=true;net.auth="WPA2-Enterprise";
    check(!xmb::canJoinFromPad(net),"an enterprise network is not joinable");
    net.auth="WPA-PSK";
    check(!xmb::canJoinFromPad(net),"a WPA1 network is not joinable");

    check(xmb::passphraseProblem("12345678").isEmpty(),"8 characters is accepted");
    check(!xmb::passphraseProblem("1234567").isEmpty(),"7 characters is refused");
    check(!xmb::passphraseProblem(QString()).isEmpty(),"empty is refused");
    check(xmb::passphraseProblem(QString(63,QLatin1Char('a'))).isEmpty(),"63 characters is accepted");
    check(!xmb::passphraseProblem(QString(64,QLatin1Char('a'))).isEmpty(),"64 characters is refused");
    check(!xmb::passphraseProblem(QStringLiteral("abcdefg")+QChar(QChar::Null)+QStringLiteral("h")).isEmpty(),"a NUL character is refused");
    if(failures)return 1;
    std::printf("pad-only tests passed\n");
    return 0;
}
