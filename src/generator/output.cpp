#include "openosc/generator/output.hpp"
#include "openosc/platform/board.hpp"
#include "openosc/platform/interrupts.hpp"
#include <cmath>
#include <numeric>

namespace openosc::generator {
namespace {
alignas(32) uint16_t tables[2][1024] __attribute__((section(".generator")));
// TIM13 PWM on PA6 (AF9): the user's square output and the calibration reference, one setup.
void startPwm(const OutputPlan &plan, unsigned dutyPermille) {
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM13_CLK_ENABLE();
    TIM13->CR1 = 0;
    TIM13->PSC = plan.timer.prescaler;
    TIM13->ARR = plan.timer.reload;
    TIM13->CCR1 = plan.compare;
    TIM13->CCMR1 = (6U << 4) | TIM_CCMR1_OC1PE;
    if (dutyPermille == 0)
        TIM13->CCMR1 = 4U << 4;
    if (dutyPermille == 1000)
        TIM13->CCMR1 = 5U << 4;
    TIM13->CCER = TIM_CCER_CC1E;
    TIM13->EGR = TIM_EGR_UG;
    TIM13->SR = 0;
    GPIO_InitTypeDef gpio{};
    gpio.Pin = GPIO_PIN_6;
    gpio.Pull = GPIO_NOPULL;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF9_TIM13;
    HAL_GPIO_Init(GPIOA, &gpio);
    TIM13->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
}
void stopPwm() {
    TIM13->CR1 &= ~TIM_CR1_CEN;
    TIM13->CCER = 0;
}
void floatJack() {
    GPIO_InitTypeDef pin{};
    pin.Pin = GPIO_PIN_6;
    pin.Mode = GPIO_MODE_ANALOG;
    HAL_GPIO_Init(GPIOA, &pin);
}
}
// The APB1 timer clock read at a boundary (a setting, ON, retime, the reference's start), never each
// pass: it is an RCC (SRD) read path the capture DMA shares (GitHub #33). True when it moved since the
// last read; a plan made at the clock before is then stale.
bool Output::readClock() {
    const uint32_t hz = TimerClock::apb1();
    const bool moved = hz != timerHz_;
    timerHz_ = hz;
    return moved;
}
Output::Output(PeripheralResources &resources) : resources_(resources), banks_(tables) {}
bool Output::configure(const Settings &settings) {
    if (readClock()) configured_ = false; // Planned at another clock: not the same any more.
    if (configured_ && settings.valid() && settings_.same(settings)) return true;
    return replan(settings);
}
bool Output::replan(const Settings &settings) {
    const bool arbitrary = settings.arbitrary();
    if (arbitrary && !banks_.loaded()) {
        // Selected with no waveform (after a reset): kept as asked, off until one is committed. Not
        // while the output is on: what plays stays.
        if (enabled_ || !settings.valid()) return false;
        settings_ = settings; plan_ = {}; configured_ = false; status_ = DataStatus::NoData;
        return true;
    }
    OutputPlan plan;
    if (!OutputPlan::calculate(settings, timerHz_, plan, banks_.points()))
        return false;
    // A built table never goes into the loaded waveform's bank; when that leaves it only the bank that
    // plays, the table is built there after the halt (and the previous one again if the start fails).
    const unsigned playingBank = playing();
    const bool table = !arbitrary && !plan.pwm;
    const unsigned next = arbitrary ? banks_.bank() : banks_.tableBank(activeBank_, playingBank);
    const bool inPlace = table && next == playingBank;
    if (table) banks_.claim(next);
    if (table && !inPlace && !WaveTable::build(settings, tables[next], plan.count))
        return false;
    const bool wasEnabled = enabled_;
    if (wasEnabled && !halt())
        return false;
    if (inPlace) WaveTable::build(settings, tables[next], plan.count);
    const auto previousSettings = settings_;
    const auto previousPlan = plan_;
    const auto previousBank = activeBank_;
    const bool wasConfigured = configured_;
    settings_ = settings;
    plan_ = plan;
    activeBank_ = next;
    configured_ = true;
    if (wasEnabled) {
        if (apply()) return true;
        const auto failure = status_;
        if (!halt()) return false;
        settings_ = previousSettings; plan_ = previousPlan; activeBank_ = previousBank; configured_ = wasConfigured;
        if (inPlace && wasConfigured) WaveTable::build(previousSettings, tables[previousBank], previousPlan.count);
        if (wasConfigured && apply()) status_ = failure;
        else status_ = DataStatus::HardwareError;
        releaseStopped();
        if (!enabled_) referenceHeld_ = true;
        return false;
    }
    status_ = DataStatus::Ok;
    return true;
}
bool Output::halt() {
    TIM6->CR1 &= ~TIM_CR1_CEN;
    stopPwm();
    DAC2->CR = 0;
    BDMA2_Channel0->CCR &= ~BDMA_CCR_EN;
    for (unsigned wait = 0; (BDMA2_Channel0->CCR & BDMA_CCR_EN) && wait < 10000; ++wait)
        __NOP();
    if (BDMA2_Channel0->CCR & BDMA_CCR_EN) {
        status_ = DataStatus::HardwareError;
        referenceHeld_ = true;
        return false;
    }
    BDMA2->IFCR = BDMA_FLAG_GL0;
    __DSB();
    enabled_ = false;
    floatJack();
    return true;
}
bool Output::apply() {
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM6_CLK_ENABLE();
    __HAL_RCC_TIM13_CLK_ENABLE();
    __HAL_RCC_DAC2_CLK_ENABLE();
    __HAL_RCC_BDMA2_CLK_ENABLE();
    if (!halt())
        return false;
    if (plan_.pwm) {
        startPwm(plan_, settings_.dutyPermille);
    } else {
        // The capture yields the bus first: no BDMA request while it runs above the loaded rate.
        if (client_ && !client_->dacStreamStarting()) {
            status_ = DataStatus::Busy;
            return false;
        }
        floatJack();
        TIM6->CR1 = 0;
        TIM6->PSC = plan_.timer.prescaler;
        TIM6->ARR = plan_.timer.reload;
        TIM6->CR2 = TIM_CR2_MMS_1;
        TIM6->EGR = TIM_EGR_UG;
        TIM6->SR = 0;
        DAC2->MCR = 0;
        DAC2->DHR12R1 = tables[activeBank_][0];
        DMAMUX2_Channel0->CCR = BDMA_REQUEST_DAC2_CH1;
        BDMA2_Channel0->CPAR = uint32_t(reinterpret_cast<uintptr_t>(&DAC2->DHR12R1));
        BDMA2_Channel0->CM0AR = uint32_t(reinterpret_cast<uintptr_t>(tables[activeBank_]));
        BDMA2_Channel0->CNDTR = plan_.count;
        BDMA2_Channel0->CCR =
            BDMA_CCR_DIR | BDMA_CCR_CIRC | BDMA_CCR_MINC | BDMA_CCR_PSIZE_0 | BDMA_CCR_MSIZE_0;
        DAC2->SR = DAC_SR_DMAUDR1;
        DAC2->CR = DAC_CR_EN1 | DAC_CR_TEN1 | DAC_CR_TSEL1_0 | DAC_CR_TSEL1_2 | DAC_CR_DMAEN1;
        __DMB();
        BDMA2_Channel0->CCR |= BDMA_CCR_EN;
        Board::delay(1);
        TIM6->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
        sweepBegin_ = sweepLast_ = sweepShown_ = Board::milliseconds();
    }
    enabled_ = true;
    status_ = DataStatus::Ok;
    return true;
}
void Output::stopped(OutputFault fault) {
    fault_ = fault;
    ++faults_;
}
bool Output::enable() {
    if (enabled_)
        return true;
    stopReference(); // The user's output takes the jack and TIM13.
    // A clock change no retime() followed (a refused restart's safe clock) leaves a stale plan.
    if (readClock()) configured_ = false;
    // A refused ON (Unsupported, Busy, a failed start) keeps the jack quiet until an explicit OFF.
    referenceHeld_ = true;
    if (settings_.arbitrary() && !banks_.loaded()) { status_ = DataStatus::NoData; return false; } // Nothing to play.
    if (!configured_ && !configure(settings_)) {
        // Only a setting kept from another clock (a run-mode change, the boot's restore) gets here:
        // configure() refuses a new one before it is kept.
        OutputPlan probe;
        if (settings_.valid() && !OutputPlan::calculate(settings_, timerHz_, probe, banks_.points())) {
            status_ = DataStatus::Unsupported;
            stopped(OutputFault::Limit);
        }
        return false;
    }
    if (!lease_.valid() && !resources_.acquire(PeripheralResources::GeneratorDma|PeripheralResources::OutputJack, lease_)) {
        status_ = DataStatus::Busy;
        return false;
    }
    if (apply()) { referenceHeld_ = false; return true; }
    releaseStopped();
    return false;
}
ArbitraryBanks::Stage Output::beginArbitrary(const void *owner) {
    const auto stage = banks_.begin(owner, activeBank_, playing());
    // The table kept for a later ON of another shape may be the stage's bank: built again then.
    if (stage == ArbitraryBanks::Stage::Ready && banks_.staged() == activeBank_) configured_ = false;
    return stage;
}
Output::Commit Output::commitArbitrary(const void *owner, unsigned points, ArbitrarySource source) {
    if (banks_.lost(owner)) { banks_.abort(owner); return Commit::Lost; }
    ArbitraryBanks::Undo undo;
    if (!banks_.commit(owner, points, source, undo)) { banks_.abort(owner); return Commit::Refused; }
    if (!settings_.arbitrary()) return Commit::Done; // Kept for when Arbitrary is selected.
    readClock();
    const bool wasEnabled = enabled_;
    if (replan(settings_)) return Commit::Done; // Planned for the new points, and playing if it was on.
    if (!wasEnabled) { // Off: kept, planned again at ON (its rate may not play at this clock).
        configured_ = false; plan_ = {};
        return Commit::Done;
    }
    // On and refused or failed to start: the previous waveform (its bank untouched) plays again with
    // its plan (replan() restarted it).
    banks_.rollback(undo);
    return Commit::Refused;
}
// After a start that did not go through: once this output's own DAC stream is confirmed stopped,
// the jack and its DMA go back (the DMM serial output may take them). A halt whose BDMA would not
// disable keeps them: that stream may still be running.
void Output::releaseStopped() {
    if (!enabled_ && !(BDMA2_Channel0->CCR & BDMA_CCR_EN)) lease_.release();
}
void Output::disable() {
    stopReference();
    if (lease_.valid()) {
        if (!halt())
            return;
        lease_.release();
    }
    status_ = DataStatus::Ok;
    referenceHeld_ = false; // The explicit OFF: the reference may drive the jack again.
}
// The reference: TIM13 PWM on PA6 (AF9), planned exactly at the APB1 timer clock that runs (the
// factory's PSC from the core MHz is exact only where the timer clock is the core's). Not while the
// user's output or its unfinished halt holds the jack, nor when the jack is leased elsewhere. The
// clock is read once per start: every clock change stops the reference first (suspendForClock, the
// shutdown's disable()), so a running reference never needs it again.
bool Output::startReference() {
    if (referenceOn_ || enabled_ || lease_.valid()) return referenceOn_;
    if (!resources_.acquire(PeripheralResources::OutputJack, referenceLease_)) return false;
    if (readClock()) configured_ = false; // The user's plan too was made at the clock before.
    OutputPlan plan;
    if (!OutputPlan::calculate(referenceSettings(), timerHz_, plan) || !plan.pwm) { referenceLease_.release(); return false; }
    startPwm(plan, referenceSettings().dutyPermille);
    referenceOn_ = true;
    return true;
}
void Output::stopReference() {
    if (!referenceOn_) return;
    stopPwm();
    floatJack();
    referenceOn_ = false;
    referenceLease_.release();
}
void Output::reference(bool allowed) {
    if (!allowed || enabled_ || referenceHeld_) { stopReference(); return; }
    if (!referenceOn_) startReference(); // Running: no clock read (no RCC access each pass).
}
// A DAC underrun stops the DMA requests for good (the stream must be set up again), a BDMA transfer
// error stops the channel: the output is halted, OFF, HardwareError, and the stop counted once
// (faults(): the UI's toast, SCPI's -240). Never restarted here: the same rate would underrun again,
// and the reference neither (referenceHeld_) until the user's explicit OFF.
// The sweep: every 10 ms TIM6's prescaler and reload follow the sweep's position (the table stays; its
// samples a cycle, plan_.points, are fixed for the whole sweep), so the frequency is the update rate over
// those samples. The registers are preloaded: a change takes hold at the next update, never inside one.
// plan_.actualHz follows about every 100 ms, for the screen.
void Output::stepSweep() {
    const uint32_t now = Board::milliseconds();
    if (now - sweepLast_ < 10) return;
    sweepLast_ = now;
    const auto &s = settings_;
    const double pass = double(s.sweepTenths) * 100.0; // Milliseconds a pass.
    const double elapsed = double(now - sweepBegin_);
    double position = std::fmod(elapsed, s.sweepDirection == SweepDirection::UpDown ? 2 * pass : pass) / pass; // 0..1 (0..2 up and down).
    if (s.sweepDirection == SweepDirection::Down) position = 1 - position;
    else if (s.sweepDirection == SweepDirection::UpDown && position > 1) position = 2 - position;
    const double low = s.sweepLowHz(), high = s.sweepHighHz();
    const double frequency = s.sweep == SweepMode::Log ? low * std::pow(high / low, position) : low + (high - low) * position;
    const double rate = std::round(frequency * plan_.points);
    if (!(rate >= 1) || rate > 4294967295.0) return;
    TimerPlan timer;
    if (!TimerPlan::calculate(timerHz_, {uint32_t(rate), 1}, timer, DacCapabilities::minimumDivider(timerHz_))) return;
    TIM6->PSC = timer.prescaler;
    TIM6->ARR = timer.reload;
    plan_.timer = timer;
    if (now - sweepShown_ >= 100) {
        sweepShown_ = now;
        uint64_t numerator = timer.actualHz.numerator, denominator = uint64_t(timer.actualHz.denominator) * plan_.points;
        const uint64_t reduced = std::gcd(numerator, denominator);
        plan_.actualHz = {numerator / reduced, denominator / reduced};
    }
}
// The jack nobody drives (the generator off, no reference, no serial output): PA6 is held low, not left
// floating. A floating jack picks up the scope's 20 kHz offset PWM (TIM8) and shows it on the terminal.
// The probe lease tells that no other user holds the jack; it is let go at once. A user that takes the
// jack (the output, the reference) sets its own mode; if the lease is taken without it, the pin is let go.
void Output::parkJack() {
    PeripheralLease probe;
    const bool free = resources_.acquire(PeripheralResources::OutputJack, probe);
    __HAL_RCC_GPIOA_CLK_ENABLE();
    const bool parked = ((GPIOA->MODER >> 12) & 3U) == 1U;
    if (free && !parked) {
        GPIOA->BSRR = GPIO_PIN_6 << 16;
        GPIO_InitTypeDef pin{};
        pin.Pin = GPIO_PIN_6;
        pin.Mode = GPIO_MODE_OUTPUT_PP;
        pin.Pull = GPIO_NOPULL;
        pin.Speed = GPIO_SPEED_FREQ_LOW;
        HAL_GPIO_Init(GPIOA, &pin);
    } else if (!free && parked) floatJack();
}
void Output::service() {
    if (enabled_ && !plan_.pwm && settings_.sweeping() && plan_.points) stepSweep();
    if (enabled_ && !plan_.pwm && ((BDMA2->ISR & BDMA_FLAG_TE0) || (DAC2->SR & DAC_SR_DMAUDR1))) {
        const auto fault = (BDMA2->ISR & BDMA_FLAG_TE0) ? OutputFault::Transfer : OutputFault::Underrun;
        if (!halt())
            return;
        lease_.release();
        status_ = DataStatus::HardwareError;
        referenceHeld_ = true;
        stopped(fault);
    }
    if (!enabled_ && !referenceOn_) parkJack();
}
} // namespace openosc::generator
