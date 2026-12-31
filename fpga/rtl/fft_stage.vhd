library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.dsp_pkg.all;
use work.rom.all;

-- Radix-2 DIF, single-path delay feedback. Each valid input advances the delay.
-- Differences are rotated on readout, keeping multipliers outside the feedback path.
entity fft_stage is
    generic (delay : positive);
    port (clk, rst, valid_i : in std_logic;
          x : in iq;
          valid_o : out std_logic;
          y : out iq);
end entity;

architecture rtl of fft_stage is
    type delay_ram is array(0 to delay-1) of std_logic_vector(49 downto 0);
    signal store : delay_ram;
    attribute ram_style : string;
    attribute ram_style of store : signal is "distributed";
    signal old, feedback : iq;
    signal addr : natural range 0 to delay-1 := 0;
    signal half, primed, v0, v1, v2 : std_logic := '0';
    signal a : iq;
    signal wr, wi : coeff;
    signal rr, ii, ri, ir : signed(42 downto 0);
    signal real_sum, imag_sum : signed(43 downto 0);
    signal unit1, unit2 : iq;
    function half_sum(u,v : sample) return sample is
    begin return rounded(resize(u,26)+resize(v,26),1); end;
    function half_diff(u,v : sample) return sample is
    begin return rounded(resize(u,26)-resize(v,26),1); end;
begin
    old <= (signed(store(addr)(49 downto 25)),signed(store(addr)(24 downto 0)));
    feedback <= x when half='0' else (half_diff(old.re,x.re),half_diff(old.im,x.im));
    process(clk)
    begin
        if rising_edge(clk) then
            if valid_i='1' and rst='0' then
                store(addr) <= std_logic_vector(feedback.re) & std_logic_vector(feedback.im);
            end if;
        end if;
    end process;

    process(clk)
    begin
        if rising_edge(clk) then
            if rst='1' then
                addr <= 0; half <= '0'; primed <= '0';
                v0 <= '0'; v1 <= '0'; v2 <= '0'; valid_o <= '0';
            else
                v0 <= valid_i and primed;
                if valid_i='1' then
                    if half='0' then
                        a <= old;
                        wr <= tw_re(addr*(nfft/(2*delay)));
                        wi <= tw_im(addr*(nfft/(2*delay)));
                    else
                        a <= (half_sum(old.re,x.re),half_sum(old.im,x.im));
                        wr <= to_signed(65536,18); wi <= (others=>'0');
                    end if;
                    if addr=delay-1 then
                        addr <= 0; half <= not half; primed <= '1';
                    else addr <= addr+1;
                    end if;
                end if;
                v1 <= v0; v2 <= v1; valid_o <= v2;
                if delay<=2 then
                    -- The last two stages have only 1 and -j twiddles.
                    -- Preserve the multiplier pipeline latency and signed resize.
                    if delay=2 and wi<0 then
                        unit1 <= (a.im,resize(-resize(a.re,26),sample'length));
                    else
                        unit1 <= a;
                    end if;
                    unit2 <= unit1;
                    y <= unit2;
                else
                    rr <= a.re*wr; ii <= a.im*wi; ri <= a.re*wi; ir <= a.im*wr;
                    real_sum <= resize(rr,44)-resize(ii,44);
                    imag_sum <= resize(ri,44)+resize(ir,44);
                    y <= (rounded(real_sum,16),rounded(imag_sum,16));
                end if;
            end if;
        end if;
    end process;
end architecture;
