use std::ffi::c_void;

pub(super) type Poll = unsafe extern "C" fn(*const c_void) -> bool;

pub(super) struct Cancellation {
    pub poll: Option<Poll>,
    pub context: *const c_void,
}

impl Cancellation {
    pub fn check(&self) -> Option<()> {
        let cancelled = self.poll.is_some_and(|poll| unsafe { poll(self.context) });
        (!cancelled).then_some(())
    }
}
