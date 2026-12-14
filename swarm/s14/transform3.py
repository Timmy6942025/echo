p = '/home/timmy/echo/swarm/s14/fastlz.c'
s = open(p).read()
start = s.index('/* Cheap estimate of coded bits for a candidate table (no tree building). */')
end = s.index('\nstatic void huff_dec_init', start)
block = s[start:end]
s = s[:start] + s[end+1:]
# insert after Freqs typedef closing
anchor = '    uint64_t nseq;\n} Freqs;\n'
idx = s.index(anchor) + len(anchor)
s = s[:idx] + '\n' + block + '\n' + s[idx:]
open(p, 'w').write(s)
print('moved select_table after Freqs typedef')
