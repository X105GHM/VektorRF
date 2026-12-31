library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.dsp_pkg.all;
use work.rom.all;

-- Input is sc16 with I in the high halfword. Decimation keeps samples 0,2,4,...
entity frontend is
    port (clk, rst, valid_i, decimate, rectangular : in std_logic;
          data_i : in std_logic_vector(31 downto 0);
          valid_o : out std_logic;
          y : out iq);
end entity;

architecture rtl of frontend is
    subtype accum is signed(34 downto 0);
    type history is array(0 to 30) of accum;
    signal hi, hq : history;
    signal products_i, products_q : history;
    signal phase, vin, take, vf, vw : std_logic := '0';
    signal direct, filtered : iq;
    signal idx : natural range 0 to nfft-1 := 0;
    signal window : coeff;
    signal pr, pi : signed(42 downto 0);
begin
    process(clk)
        variable i,q : signed(15 downto 0);
    begin
        if rising_edge(clk) then
            if rst='1' then
                phase <= '0'; vin <= '0'; take <= '0'; vf <= '0'; vw <= '0'; valid_o <= '0';
                hi <= (others=>(others=>'0')); hq <= (others=>(others=>'0'));
                idx <= 0;
            else
                vin <= valid_i;
                take <= valid_i and not phase;
                if valid_i='1' then
                    phase <= (not phase) and decimate;
                    i := signed(data_i(31 downto 16)); q := signed(data_i(15 downto 0));
                    direct <= (shift_left(resize(i,25),8),shift_left(resize(q,25),8));
                    for j in fir'range loop
                        products_i(j) <= resize(i*to_signed(fir(j),18),35);
                        products_q(j) <= resize(q*to_signed(fir(j),18),35);
                    end loop;
                end if;
                if vin='1' then
                    -- Transposed FIR. History advances on every accepted input.
                    for j in 0 to 29 loop
                        hi(j) <= hi(j+1)+products_i(j+1);
                        hq(j) <= hq(j+1)+products_q(j+1);
                    end loop;
                    hi(30) <= (others=>'0'); hq(30) <= (others=>'0');
                end if;
                vf <= take;
                if take='1' then
                    if decimate='1' then
                        filtered <= (rounded(hi(0)+products_i(0),9),rounded(hq(0)+products_q(0),9));
                    else filtered <= direct;
                    end if;
                    if rectangular='1' then window <= to_signed(65536,18);
                    else window <= hann(idx);
                    end if;
                    idx <= (idx+1) mod nfft;
                end if;
                vw <= vf; valid_o <= vw;
                pr <= filtered.re*window; pi <= filtered.im*window;
                y <= (rounded(pr,16), rounded(pi,16));
            end if;
        end if;
    end process;
end architecture;
