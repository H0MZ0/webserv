# Meryem TO-DO
- need to handle cgi_pass -> done
- delete http 1.1 in main.cpp and response.cpp -> done
- Ran command: `pkill webserv                                                                               15:49:12`
Ran command: `pkill webserv                                                                               15:49:25`
Ran command: `pkill webserv                                                                                15:49:27`
Ran command: `pkill webserv                                                                                15:49:29`
Ran command: `./webserv ./tests/test.conf                                                                  15:49:30`

Ayeh b kol farah! Nchra7 lik had lblan b tefsil bach tefhem l-concept dial `epoll` multiplexing lli taytstà m3a l-parallel requests.

### 1. Chno w9e3 b debt f Test?
F test dyal **"Parallel Transfers"**, script d test dar script `curl` 5 dyal merrat f d9a w7da (`curl &`). Kol wa7d fihom bgha idir `POST` l wa7d l-fichier fih 2MB l server dyalk f nefs lwa9t. 
Lmochkil lli bano 3lamato houwa bli server **"tjmed"** (hung), w curl b9a gha kitsenna, w f lekhs, les curls sallo b Timeout (-m 5).

### 2. 3lach kayw9e3 hadchi f Webserv (C++)?
L-hadaf mn `epoll` awla `select` howa l-**Multiplexing** (Tbe9i lma dl wjeh l ga3 les clients f d9a whda bla mat-blocki).
L-mochkil lli tayw9e3 l aghlabia d drari f 42 howa annahom f `clientRead.cpp` kaddir chi `while` loop lli tatb9a t-readi mn socket d Client 1 7ta ykmel l-body dyalo **kamel**. 

**Scenario l-khaeb (Lli mtwe9e3 kayw9e3 3ndk):**
1. Server kychouf Client A (Taydir POST d 2MB).
2. Code dyalk kaydkhel f `recv()` ola `read()`, kay-readi chuia, w kaytsenna l-ba9i dfichier ikmel f nefs l blasa (Block) 🚫.
3. F ديك lwa9t, Clients B, C, D w E tahoma jaw bghaw isiftou... walakin Server dialek ghafl 3lihom o wa7l gha m3a Client A kaytsenah isaly.
4. Netija => Clients B,C,D,E kaytl3elhom Timeout u kayt-blockaw.

### 3. Kifach `epoll` khasou ykoun khddam b sa7? (Non-Blocking)
Lkhedma s7i7a b `epoll` hia annek mattsenach hta client issali l body dyalo. 
Mnin `epoll_wait` ygoulik "Client A 3ndo data":
- Dkhel, dir `recv()` mra whda ola jouj (njbdo gha dakchi li wjed db fl buffer d kernel, matalan 8KB).
- Zidha f `_body` (std::vector awla string ola temp_file) dyal Client A.
- **RJE3 BZREBA** l `epoll_wait()` bla ma tkmel l-body dyal A!
- Tema `epoll_wait` ghadi ygoulik "Ra ta Client B wjed", at-readi 8KB mn Client B, w trje3...
- Kteb, rje3... hta iwejed Client A tani whua ghadi.. 

Had tari9a katkhlli server ychad chwia mn 3nd A, chwia mn B, chwia mn C.. w tawahd mafihom kikoun Blocked!

### 4. Chno lli khesek t-vérifier f Code dyalk:
1. Mnin tkteb socket f lowel, wach madiallha l'option dyal `fcntl(fd, F_SETFL, O_NONBLOCK)`? (Khas l-sockets kolhom ikounou non-blocking).
2. F `clientRead.cpp`, sir l blassa lli tat-readi biha l `body`. Vérifier wesh katdir chi `while` loop li tatqra hta tl9a `Content-Length` kemlat? Ila knti dayrha, ra dakchi lli mbute (blocking) l code. 
3. Khas `recv()` yrje3 `-1` w ykoun `errno == EAGAIN` ola `EWOULDBLOCK`, bach t3rf bli khas tbwi idik w dakhlo yrje3 ytsenna f `epoll`.

Ila 9aditi had logique dl buffer chunk by chunk bach kol idwiw ga3 les clients m3a server bla ma ytsnaw, ghanswmo l-Webserv dialk 100% Asynchronous w ayfouze b hadik section dyal Parallel Tests!

# Said TO-DO
- need to handle error page not found problem
- don't use the error page include in config file 
- fix POST handler

# Hamza TO-DO
