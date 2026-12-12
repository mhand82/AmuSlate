/* Amuslate Shared E-Ink Shell Controller */
(function(){
  window.AmuslateShell = {
    hapticsOn: true,
    init: function(gameTitle) {
      const wrap = document.getElementById('viewport-wrap');
      function fit() {
        const sx = window.innerWidth / 800;
        const sy = window.innerHeight / 480;
        const s = Math.min(sx, sy, 1.35);
        wrap.style.transform = 'scale(' + s.toFixed(4) + ')';
      }
      window.addEventListener('resize', fit);
      fit();
      const hapBtn = document.getElementById('haptics-toggle');
      if (hapBtn) {
        hapBtn.addEventListener('click', () => {
          this.hapticsOn = !this.hapticsOn;
          hapBtn.textContent = this.hapticsOn ? 'HAPTICS: ON' : 'HAPTICS: OFF';
          hapBtn.classList.toggle('active', this.hapticsOn);
          this.pulse(1);
        });
      }
      const refBtn = document.getElementById('refresh-btn');
      if (refBtn) {
        refBtn.addEventListener('click', () => this.refreshScreen());
      }
    },
    pulse: function(effectId) {
      if (!this.hapticsOn) return;
      if (navigator.vibrate) {
        const ms = effectId === 47 ? [30, 30, 30] : effectId === 52 ? [60, 40, 80] : [18];
        navigator.vibrate(ms);
      }
    },
    refreshScreen: function() {
      const wrap = document.getElementById('viewport-wrap');
      if (!wrap) return;
      wrap.classList.add('eink-flash');
      setTimeout(() => wrap.classList.remove('eink-flash'), 120);
    },
    openModal: function(id) {
      const el = document.getElementById(id);
      if (el) el.classList.add('open');
      this.pulse(1);
    },
    closeModal: function(id) {
      const el = document.getElementById(id);
      if (el) el.classList.remove('open');
      this.pulse(1);
    }
  };
})();
