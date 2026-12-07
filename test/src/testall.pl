#!/usr/bin/perl
use warnings;
use strict;
use TAP::Harness;
# Tests stay quiet under the harness; run one directly to see its log.
$ENV{HARNESS_ACTIVE} = 1;
# Wine's own fixme/err lines are not test output.
$ENV{WINEDEBUG} //= '-all';
my $harness = TAP::Harness->new({
        timer => 1,
        color => 1,
	exec => sub {
		my ($harness, $test_file) = @_;
		# Let Perl tests run.
		return undef if $test_file =~ /[.].pl$/;
		# Git Bash perl reports $^O as msys. The .exe is still native.
		if ($test_file =~ /\.exe$/i) {
			if ($^O eq 'MSWin32' || $^O eq 'msys') {
				return [ $test_file ] if -f $test_file;
			}
			return [ 'wine', $test_file ] if -f $test_file;
		} elsif (-x $test_file) {
			return [ $test_file ];
		}
		die "Unknown test file type - $test_file\n";
	},
});
# Start Wine's services away from the harness pipes.  Started by a
# test, they would hold its stderr open, and the harness would wait
# seconds for them each time.
system('wine wineboot </dev/null >/dev/null 2>&1')
	if $^O !~ /^(MSWin32|msys)$/ and grep { /\.exe$/i } @ARGV;

my $aggregator = $harness->runtests(@ARGV);
exit($aggregator->all_passed ? 0 : 1);
