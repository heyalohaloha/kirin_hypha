#include "../../src/live_compare/LiveCompareAaxGroup.h"
#include <cassert>
using Group=hypha::live_compare::AaxGroupMembership;
int main() {
    Group a,b;
    assert(a.status()==Group::Status::unknown && !a.alone());
    a.assign(17,true);
    assert(a.status()==Group::Status::single && a.alone());
    b.assign(17,true);
    assert(a.status()==Group::Status::multiple && !a.alone());
    assert(b.status()==Group::Status::multiple && !b.alone());
    b.assign(31,true);
    assert(a.status()==Group::Status::single && b.status()==Group::Status::single);
    // Closing one channel, moving an instance to a new track and
    // reopening the same project group must not leave its old member.
    for (unsigned i = 0; i != 6; ++i) {
        const auto report = static_cast<unsigned long long> (101 + i * 3);
        Group retained;
        retained.assign(report, true);
        assert(retained.status() == Group::Status::single);
        {
            Group unnamed;
            unnamed.assign(report, false);
            assert(unnamed.status() == Group::Status::unknown);
            assert(retained.status() == Group::Status::single);
            Group right;
            right.assign(report, true);
            assert(retained.status() == Group::Status::multiple);
            assert(right.status() == Group::Status::multiple);
            right.assign(report + 1, true);
            assert(retained.status() == Group::Status::single);
            assert(right.status() == Group::Status::single);
            right.assign(report, true);
            assert(retained.status() == Group::Status::multiple);
        }
        assert(retained.status() == Group::Status::single);
        {
            Group reopened;
            reopened.assign(report, true);
            assert(reopened.status() == Group::Status::multiple);
            reopened.assign(report, false);
            assert(reopened.status() == Group::Status::unknown);
            assert(retained.status() == Group::Status::single);
        }
        assert(retained.status() == Group::Status::single);
    }
    a.assign(0,false);
    assert(a.status()==Group::Status::unknown && !a.alone());
}
