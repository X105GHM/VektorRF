library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- Receive-only OOK edge extractor. Each window averages 16 complex samples.
-- At 2 MS/s the output tick is 8 us. A gap in the input must assert clear.
entity pulse_rx is
    port (
        clk, clear, valid : in std_logic;
        i_in, q_in : in signed(15 downto 0);
        high_threshold, low_threshold : in unsigned(31 downto 0);
        edge_valid, previous_level, trigger : out std_logic;
        duration : out unsigned(31 downto 0)
    );
end entity;

architecture rtl of pulse_rx is
    signal i_sq,q_sq : signed(31 downto 0);
    signal power : unsigned(31 downto 0);
    signal v1,v2,window_valid,level : std_logic;
    signal count : natural range 0 to 15;
    signal total : unsigned(35 downto 0);
    signal mean, ticks : unsigned(31 downto 0);
    signal streak : natural range 0 to 3;
begin
    process(clk)
        variable next_power : unsigned(35 downto 0);
    begin
        if rising_edge(clk) then
            edge_valid <= '0';
            trigger <= '0';
            window_valid <= '0';
            if clear='1' then
                v1 <= '0'; v2 <= '0'; count <= 0; streak <= 0;
                level <= '0'; previous_level <= '0';
                ticks <= (others=>'0'); total <= (others=>'0');
                duration <= (others=>'0');
            else
                v1 <= valid;
                v2 <= v1;
                if valid='1' then
                    i_sq <= i_in*i_in;
                    q_sq <= q_in*q_in;
                end if;
                if v1='1' then power <= unsigned(i_sq)+unsigned(q_sq); end if;
                if v2='1' then
                    next_power := total+power;
                    if count=15 then
                        window_valid <= '1';
                        mean <= next_power(35 downto 4);
                        total <= (others=>'0');
                        count <= 0;
                    else
                        total <= next_power;
                        count <= count+1;
                    end if;
                end if;
                if window_valid='1' then
                    if ticks/=x"FFFFFFFF" then ticks <= ticks+1; end if;
                    if (level='0' and mean>=high_threshold) or (level='1' and mean<low_threshold) then
                        if streak=3 then
                            edge_valid <= '1';
                            previous_level <= level;
                            trigger <= not level;
                            duration <= ticks;
                            ticks <= to_unsigned(1,32);
                            level <= not level;
                            streak <= 0;
                        else
                            streak <= streak+1;
                        end if;
                    else
                        streak <= 0;
                    end if;
                end if;
            end if;
        end if;
    end process;
end architecture;
