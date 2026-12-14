p = '/home/timmy/echo/swarm/s14/fastlz.c'
s = open(p).read()
s = s.replace('g_ell.packed', 'ell.packed').replace('&g_ell', 'ell')
s = s.replace('g_eml.packed', 'eml.packed').replace('&g_eml', 'eml')
s = s.replace('g_eof.packed', 'eof.packed').replace('&g_eof', 'eof')
open(p, 'w').write(s)
print('done')
