impl FileBin {
    unsafe fn copy(&self) -> Option<Bin> {
        if !self.x.is_finite() || self.mask > 63 {
            return None;
        }
        let mut nums = [None; 5];
        for (i, v) in nums.iter_mut().enumerate() {
            if self.mask & (1 << i) != 0 {
                if !self.value[i].is_finite() {
                    return None;
                }
                *v = Some(self.value[i]);
            }
        }
        let [mut pre, mut post, mut delta, mut low, mut high] = nums;
        let mut reason = unsafe { string(self.reason) }?;
        if reason == "The sweep ended before this frequency settled." && self.mask != 0 {
            return None;
        }
        let state = if self.mask & 32 != 0 && self.mask & 7 != 0 && reason.is_empty() {
            State::Measured
        } else if reason.contains("VARYING") {
            State::Varying
        } else if reason == "Noise keeps this from settling on one value."
            || reason == "This frequency cannot be resolved with noise. See the sweep result."
        {
            State::NotMeasured
        } else if reason.contains("COHERENCE") || reason.contains("NONLINEAR") {
            State::LowCoherence
        } else if reason.contains("FLOOR") {
            State::BelowFloor
        } else if reason.contains("OUT OF RANGE")
            || reason == "OUTSIDE PINK RANGE"
            || reason == "The sweep ended before this frequency settled."
        {
            State::OutOfRange
        } else if reason.contains("UNCALIBRATED") {
            State::Uncalibrated
        } else if reason.contains("DELAY UNSTABLE") {
            State::DelayUnstable
        } else {
            State::NotMeasured
        };
        // Do not trust scalar flags when the reason contradicts them. Only actual
        // input coordinate and ordered repeat range survive VARYING.
        if state != State::Measured {
            post=None; delta=None;
            if state==State::Varying {
                pre=pre.filter(|v|*v==self.x);
                if !matches!((low,high),(Some(a),Some(b)) if a<=b){low=None;high=None;}
            }else{pre=None;low=None;high=None;}
            if reason.is_empty(){reason="NO QUALIFIED RESPONSE".into();}
        }
        Some(Bin {
            x: self.x,
            pre,
            post,
            delta,
            low,
            high,
            state,
            reason,
        })
    }
}
