# Approximate head 4 transaction timing on macOS using read-only sysctl polling.
# Run in a separate session while a16-motion is already moving.
require 'fiddle/import'

module KernelStats
  extend Fiddle::Importer
  dlload Fiddle.dlopen(nil)
  extern 'int sysctlbyname(const char*,void*,void*,void*,size_t)'
end

duration = Float(ARGV.fetch(0, '22'))
abort 'Choose a duration from 1 to 600 seconds' unless (1..600).cover?(duration)
value = "\0" * 8
size = [8].pack('Q')
read_count = lambda do
  rc = KernelStats.sysctlbyname('debug.nvaccel_iop_ok_h4', value, size, nil, 0)
  abort 'Expected the head 4 64-bit IOP counter' unless rc == 0 && size.unpack1('Q') == 8
  value.unpack1('Q')
end
clock = lambda { Process.clock_gettime(Process::CLOCK_MONOTONIC) }
initial = previous = read_count.call
start = clock.call
last = nil
intervals = []
missed = 0
while clock.call - start < duration
  sleep 0.0009
  count = read_count.call
  next if count == previous
  abort 'Counter reset' if count < previous
  now = clock.call
  delta = count - previous
  missed += delta - 1
  intervals << (now - last) * 1000 if last && delta == 1
  last = now
  previous = count
end
elapsed = clock.call - start
printf "%.2f transactions/s, %d unobserved increments\n", (previous-initial)/elapsed, missed
abort 'No consecutive transactions observed' if intervals.empty?
intervals.sort!
puts "#{intervals.size} observed intervals (ms), includes polling jitter"
[0.10, 0.50, 0.90, 0.99].each do |q|
  printf "p%d %.2f\n", (100*q).round, intervals[(intervals.size*q).floor]
end
printf ">= 25 ms: %.2f%%\n", 100.0 * intervals.count { |v| v >= 25 } / intervals.size
