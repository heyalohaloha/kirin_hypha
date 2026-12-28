#include "signal/ConfirmedDeviceBuffer.h"
#include <cstring>
#include <iostream>
using namespace hypha::signal_product::confirmed_buffer;
int main(){
 unsigned failures=0;
 auto check=[&](bool ok,const char* s){std::cout<<s<<" "<<(ok?"PASS":"FAIL")<<"\n";failures+=!ok;};
 Request post{};std::strcpy(post.project,"post");std::strcpy(post.instance,"POST");
 std::strcpy(post.executable,"Cubase14");post.prepare=11;post.now=2'000'000'000;
 post.frames=512;post.rate=48000;post.pid=42;post.post=1;post.wrapper=2;post.windows=1;
 Book book;
 check(book.confirm(post),"valid POST confirm");
 Word id=0;const Word original=book.identity();
 auto old=post;old.now--;
 check(!book.read(old,id)&&id==0&&book.identity()==original,
       "older registered endpoint read is refused without changing new choice");
 old.rate=44100;
 check(!book.read(old,id)&&id==0&&book.identity()==original,
       "old-format callback cannot withdraw a newer explicit choice");
 auto invalid=post;invalid.post=2;
 check(!book.confirm(invalid)&&book.identity()==original,
       "nonboolean POST role is not consent");
 invalid=post;invalid.windows=2;
 check(!book.read(invalid,id)&&id==0&&book.identity()==original,
       "nonboolean platform cannot revoke or join new choice");
 check(book.read(post,id)==512&&id==original,"valid current endpoint continues");
 std::cout<<failures<<" failures\n";return failures?1:0;
}
