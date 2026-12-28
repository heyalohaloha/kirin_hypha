impl Bin {
    pub(super) fn proof_consistent(&self)->bool{
        let numbers=[self.pre,self.post,self.delta,self.low,self.high];
        if !self.x.is_finite()||numbers.into_iter().flatten().any(|n|!n.is_finite()){return false;}
        match self.state{
            State::Measured=>self.reason.is_empty()&&[self.pre,self.post,self.delta].into_iter().any(|v|v.is_some()),
            State::Varying=>!self.reason.is_empty()&&self.post.is_none()&&self.delta.is_none()
                &&self.pre.is_none_or(|v|v==self.x)&&matches!((self.low,self.high),(None,None)|(Some(_),Some(_)))
                &&match (self.low,self.high){(Some(a),Some(b))=>a<=b,_=>true},
            _=>!self.reason.is_empty()&&numbers.into_iter().all(|v|v.is_none()),
        }
    }
}
