// Footer page planning with the Cursors page (include/openosc/ui/components/footer_pages.hpp).
#include "openosc/ui/components/footer_pages.hpp"
#include <unity.h>

using openosc::scope::Measurement;
using openosc::scope::ReadoutSelection;
using openosc::ui::FooterPages;

void setUp() {}
void tearDown() {}

namespace {
ReadoutSelection twoPerChannel() {
    ReadoutSelection s;
    s.values[0][0] = uint32_t(Measurement::Frequency);
    s.values[0][1] = uint32_t(Measurement::PeakToPeak);
    s.values[0][2] = uint32_t(Measurement::Off);
    s.values[0][3] = uint32_t(Measurement::Off);
    s.values[1][0] = uint32_t(Measurement::Mean);
    s.values[1][1] = uint32_t(Measurement::Rms);
    s.values[1][2] = uint32_t(Measurement::Off);
    s.values[1][3] = uint32_t(Measurement::Off);
    return s;
}
} // namespace

static void cursorsPageAddedFirstAndAutoSwitches() {
    FooterPages pages;
    const ReadoutSelection selection = twoPerChannel();
    const bool enabled[2] = {true, true};

    TEST_ASSERT_TRUE(pages.plan(selection, enabled, false, true, 0));
    TEST_ASSERT_EQUAL_UINT32(2, pages.count());
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Readouts), int(pages.kind()));

    // Paged to Scales; turning CursorsTime on switches straight to Cursors (page 0).
    pages.next();
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Scales), int(pages.kind()));
    TEST_ASSERT_TRUE(pages.plan(selection, enabled, false, true, FooterPages::CursorsTime));
    TEST_ASSERT_EQUAL_UINT32(3, pages.count());
    TEST_ASSERT_EQUAL_UINT32(0, pages.page());
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Cursors), int(pages.kind()));
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Readouts), int(pages.kind(1)));
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Scales), int(pages.kind(2)));

    // Readout cells on page 1 still map to each channel's slots 0..1.
    TEST_ASSERT_EQUAL_UINT8(0, pages.cell(1, 0).channel);
    TEST_ASSERT_EQUAL_UINT8(0, pages.cell(1, 0).slot);
    TEST_ASSERT_EQUAL_UINT8(1, pages.cell(1, 2).channel);
    TEST_ASSERT_EQUAL_UINT8(0, pages.cell(1, 2).slot);
}

static void pagingAwayStaysPutUntilModeChanges() {
    FooterPages pages;
    const ReadoutSelection selection = twoPerChannel();
    const bool enabled[2] = {true, true};

    pages.plan(selection, enabled, true, true, FooterPages::CursorsTime);
    TEST_ASSERT_EQUAL_UINT32(4, pages.count()); // Cursors, Spectrum, Readouts, Scales
    pages.next();
    TEST_ASSERT_EQUAL_UINT32(1, pages.page());
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Spectrum), int(pages.kind()));

    // Re-planning with the same cursor mode (e.g. moving cursors) keeps the user on page 1.
    TEST_ASSERT_FALSE(pages.plan(selection, enabled, true, true, FooterPages::CursorsTime));
    TEST_ASSERT_EQUAL_UINT32(1, pages.page());

    // Changing cursor mode switches back to the Cursors page.
    TEST_ASSERT_TRUE(pages.plan(selection, enabled, true, true, FooterPages::CursorsTime | FooterPages::CursorsLevel));
    TEST_ASSERT_EQUAL_UINT32(0, pages.page());
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Cursors), int(pages.kind()));
}

static void maximumFivePagesFitsAllKinds() {
    FooterPages pages;
    ReadoutSelection selection = twoPerChannel();
    selection.values[0][2] = uint32_t(Measurement::Minimum);
    const bool enabled[2] = {true, true};

    pages.plan(selection, enabled, true, true, FooterPages::CursorsTime | FooterPages::CursorsLevel);
    TEST_ASSERT_EQUAL_UINT32(FooterPages::MaximumPages, pages.count());
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Cursors), int(pages.kind(0)));
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Spectrum), int(pages.kind(1)));
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Readouts), int(pages.kind(2)));
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Readouts), int(pages.kind(3)));
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Scales), int(pages.kind(4)));
    // Turning cursors off while on page 1 (Readouts) keeps the user on Readouts (now page 0).
    pages.plan(selection, enabled, false, true, FooterPages::CursorsTime);
    pages.next();
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Readouts), int(pages.kind()));
    TEST_ASSERT_TRUE(pages.plan(selection, enabled, false, true, 0));
    TEST_ASSERT_EQUAL_UINT32(0, pages.page());
    TEST_ASSERT_EQUAL(int(FooterPages::Kind::Readouts), int(pages.kind()));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(cursorsPageAddedFirstAndAutoSwitches);
    RUN_TEST(pagingAwayStaysPutUntilModeChanges);
    RUN_TEST(maximumFivePagesFitsAllKinds);
    return UNITY_END();
}
