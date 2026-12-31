library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package dsp_pkg is
    constant log_n : positive := 10;
    constant nfft : positive := 2**log_n;
    -- Q23 for direct IQ. FIR uses Q22 to cover the larger bound from its L1 norm.
    subtype sample is signed(24 downto 0);
    subtype coeff is signed(17 downto 0);  -- Q16
    type iq is record
        re, im : sample;
    end record;
    type iq_array is array(natural range <>) of iq;
    type coeff_array is array(natural range <>) of coeff;
    type taps is array(0 to 30) of integer;
    constant fir : taps := (-8,0,70,0,-247,0,643,0,-1415,0,2883,0,-6101,0,20561,
                             32764,20561,0,-6101,0,2883,0,-1415,0,643,0,-247,0,70,0,-8);
    function rounded(x : signed; bits : positive) return sample;
    function reverse_bits(x : unsigned) return unsigned;
end package;

package body dsp_pkg is
    function rounded(x : signed; bits : positive) return sample is
    begin
        return resize(shift_right(x + 2**(bits-1),bits),sample'length);
    end;
    function reverse_bits(x : unsigned) return unsigned is
        variable y : unsigned(x'range);
    begin
        for i in x'range loop y(i) := x(x'high-i); end loop;
        return y;
    end;
end package body;
