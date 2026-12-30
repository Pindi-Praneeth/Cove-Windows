#include "brightness_request_policy.h"
#include <cassert>

int main(){
    using namespace cove::brightness;
    LatestRequest queue;
    assert(queue.Current()==0);
    auto read=queue.Begin();
    auto first=queue.Begin();
    auto latest=queue.Begin();
    assert(!queue.Accepts(read)&&!queue.Accepts(first)&&queue.Accepts(latest));
    // Older WMI completions may have been queued before a new slider event.
    assert(!ReplyMatches(latest,read));
    assert(!ReplyMatches(latest,first));
    assert(ReplyMatches(latest,latest));
    for(int n=0;n<500;++n){
        auto next=queue.Begin();
        assert(next!=0 && !queue.Accepts(latest) && queue.Accepts(next));
        latest=next;
    }
    // Both failed and successful WMI replies carry the same current ticket.
    assert(ReplyMatches(latest,latest)&&!ReplyMatches(latest,0));

    using std::chrono::milliseconds;
    ConfirmationWindow confirm;
    using Clock=ConfirmationWindow::Clock;
    const Clock::time_point at{};
    const auto quiet=milliseconds(1100);
    assert(confirm.Ready(at)); // initial open, no write to settle
    auto writing=queue.Begin();
    confirm.Wrote(at,quiet);
    assert(!confirm.Ready(at+milliseconds(1)));
    auto reopen=queue.Begin(); // interrupts old ticket but not old deadline
    assert(!queue.Accepts(writing)&&queue.Accepts(reopen));
    assert(confirm.Deadline()==at+quiet);
    assert(!confirm.Ready(at+milliseconds(1099)));
    assert(confirm.Ready(at+quiet));

    // A real newer write bypasses the wait and restarts settlement
    // relative to its own completion; reads cannot shorten the window.
    auto newer=queue.Begin();
    const auto newerAt=at+milliseconds(700);
    confirm.Wrote(newerAt,quiet);
    assert(!queue.Accepts(reopen)&&queue.Accepts(newer));
    auto anotherRead=queue.Begin();
    assert(!queue.Accepts(newer)&&queue.Accepts(anotherRead));
    assert(confirm.Deadline()==newerAt+quiet);
    assert(!confirm.Ready(at+quiet));
    assert(confirm.Ready(newerAt+quiet));
}
